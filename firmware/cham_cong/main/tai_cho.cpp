#include "tai_cho.hpp"
#include "camera.hpp"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"
#include "van_tay.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

// Phần điều khiển LCD, bàn phím, còi lấy từ thu_bo_phan/main/phan_cung.hpp (đã chạy trên bo này).

static const char *TAG = "tai_cho";
static const gpio_num_t SDA = GPIO_NUM_41, SCL = GPIO_NUM_40, COI = GPIO_NUM_47, DEN = GPIO_NUM_2, PIR = GPIO_NUM_14, NUT_XANH = GPIO_NUM_21, NUT_BOOT = GPIO_NUM_0;
static const uint8_t DIA_CHI_PHIM = 0x20;
static constexpr int64_t PIR_LAM_NONG_MS = 60 * 1000;
static constexpr int64_t BO_NHAP_SAU_MS = 10 * 1000;  // không bấm gì từng ấy thì bỏ các số đã nhập
static constexpr int64_t GIU_XEM_IP_MS = 3000;
static constexpr int64_t COI_TU_TAT_MS = 60 * 1000;
static constexpr int64_t QUET_MS = 10 * 1000;  // bằng CHO_QUET_MS của camera.cpp, chỉ để đếm ngược trên LCD
static constexpr int64_t DANG_KY_MS = 30 * 1000;
static constexpr int NHAP_TOI_DA = 8;

// Nhịp hệ thống 10 ms: pdMS_TO_TICKS(1..9) ra 0, nên cộng thêm 1 nhịp để luôn chờ đủ
static void cho_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms) + 1); }
static int64_t bay_gio() { return esp_timer_get_time() / 1000; }

static tai_cho::HamBao s_bao;
static TaskHandle_t s_task_tai_cho, s_task_van_tay;
static std::mutex s_khoa;  // giữ các chữ của LCD và trạng thái đăng ký vân tay

// ======== I2C: LCD và bàn phím, chỉ task tai_cho dùng ========
static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_lcd = nullptr, s_phim = nullptr;
static int s_lcd_dia_chi = 0;
static std::atomic<bool> s_lcd_co{false}, s_phim_co{false};
static bool s_so_do_co = false;
static char s_lcd_chu[2][17];  // chữ đang hiện trên LCD thật, để chỉ ghi lại khi có thay đổi
static char s_hien[2][17];     // chữ muốn hiện (cả khi không có LCD), cho lệnh tt

static i2c_master_dev_handle_t them(uint8_t a)
{
    i2c_device_config_t c = {};
    c.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    c.device_address = a;
    c.scl_speed_hz = 100000;
    i2c_master_dev_handle_t d = nullptr;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_bus, &c, &d));
    return d;
}

// P0..P7 của mạch I2C sau LCD = RS, RW, E, đèn nền, D4..D7
static void lcd_nua(uint8_t cao, uint8_t rs)
{
    if (!s_lcd_co) {
        return;
    }
    uint8_t d = (cao & 0xF0) | rs | 0x08, x[] = {d, (uint8_t)(d | 0x04), d};
    if (i2c_master_transmit(s_lcd, x, sizeof(x), 50) != ESP_OK) {
        s_lcd_co = false;  // i2c_tim() sẽ dò lại, khỏi chờ lỗi ở từng ký tự
        ESP_LOGW(TAG, "LCD: mất kết nối");
    }
    esp_rom_delay_us(60);
}

static void lcd_gui(uint8_t b, uint8_t rs)
{
    lcd_nua(b, rs);
    lcd_nua(b << 4, rs);
}

static void lcd_dong(int dong, const std::string &s)
{
    char moi[17];
    memset(moi, ' ', 16);
    moi[16] = 0;
    memcpy(moi, s.data(), std::min<size_t>(s.size(), 16));
    {
        std::lock_guard k(s_khoa);
        memcpy(s_hien[dong], moi, sizeof(moi));
    }
    if (!s_lcd_co || !memcmp(moi, s_lcd_chu[dong], 16)) {
        return;
    }
    lcd_gui(dong ? 0xC0 : 0x80, 0);
    for (int i = 0; i < 16; i++) {
        lcd_gui(moi[i], 0x01);
    }
    memcpy(s_lcd_chu[dong], moi, sizeof(moi));
}

static void lcd_khoi_tao()
{
    memset(s_lcd_chu, 0, sizeof(s_lcd_chu));
    cho_ms(50);
    lcd_nua(0x30, 0);
    cho_ms(5);
    lcd_nua(0x30, 0);
    cho_ms(1);
    lcd_nua(0x30, 0);
    lcd_nua(0x20, 0);
    static const uint8_t lenh[] = {0x28, 0x08, 0x01, 0x06, 0x0C};  // 4 bit 2 dòng, tắt, xóa, chạy phải, bật
    for (uint8_t l : lenh) {
        lcd_gui(l, 0);
        cho_ms(3);
    }
}

// Tìm LCD và bàn phím nếu đang thiếu, nên cắm lại dây là chạy tiếp, không cần khởi động lại bo
static void i2c_tim()
{
    for (int a = 0x21; a < 0x40 && !s_lcd_co; a++) {
        if ((a > 0x27 && a < 0x38) || i2c_master_probe(s_bus, a, 10) != ESP_OK) {
            continue;
        }
        if (s_lcd && a != s_lcd_dia_chi) {
            i2c_master_bus_rm_device(s_lcd);
            s_lcd = nullptr;
        }
        if (!s_lcd) {
            s_lcd = them(a);
        }
        s_lcd_dia_chi = a;
        s_lcd_co = true;
        lcd_khoi_tao();
        ESP_LOGI(TAG, "LCD: thấy ở 0x%02X", a);
    }
    if (!s_phim_co && i2c_master_probe(s_bus, DIA_CHI_PHIM, 10) == ESP_OK) {
        if (!s_phim) {
            s_phim = them(DIA_CHI_PHIM);
        }
        s_phim_co = true;
        ESP_LOGI(TAG, "Bàn phím: thấy PCF8574 ở 0x%02X", DIA_CHI_PHIM);
    }
}

// Kéo từng chân P0..P6 xuống 0, các chân khác để 1. Chân nào xuống 0 theo là đang có phím nối hai chân đó.
// Trả về cặp chân (a * 8 + b, a < b) hoặc -1 nếu không có hay có nhiều hơn một phím.
static int quet_cap()
{
    if (!s_phim_co) {
        return -1;
    }
    int cap = -1;
    bool nhieu = false;
    for (int i = 0; i < 7; i++) {
        uint8_t ra = (uint8_t)~(1 << i), vao = 0xFF;
        if (i2c_master_transmit(s_phim, &ra, 1, 50) != ESP_OK || i2c_master_receive(s_phim, &vao, 1, 50) != ESP_OK) {
            s_phim_co = false;
            ESP_LOGW(TAG, "Bàn phím: mất kết nối");
            return -1;
        }
        for (int j = i + 1; j < 7; j++) {
            if (!(vao & (1 << j))) {
                nhieu = nhieu || cap >= 0;
                cap = i * 8 + j;
            }
        }
    }
    uint8_t tha = 0xFF;
    i2c_master_transmit(s_phim, &tha, 1, 50);
    return nhieu ? -1 : cap;
}

static int s_hang_cua[7], s_cot_cua[7];  // chân P0..P6 là hàng/cột số mấy (0..3, 0..2), -1 nếu không

// Sơ đồ phím do thu_bo_phan dò và lưu ở phân vùng "nvs" mặc định, namespace "thu_phim"
static bool doc_so_do()
{
    memset(s_hang_cua, -1, sizeof(s_hang_cua));
    memset(s_cot_cua, -1, sizeof(s_cot_cua));
    nvs_handle_t h;
    if (nvs_open("thu_phim", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t n1 = sizeof(s_hang_cua), n2 = sizeof(s_cot_cua);
    bool ok = nvs_get_blob(h, "hang", s_hang_cua, &n1) == ESP_OK && n1 == sizeof(s_hang_cua) && nvs_get_blob(h, "cot", s_cot_cua, &n2) == ESP_OK &&
              n2 == sizeof(s_cot_cua);
    nvs_close(h);
    return ok;
}

static char ten_phim(int cap)
{
    static const char ban[4][3] = {{'1', '2', '3'}, {'4', '5', '6'}, {'7', '8', '9'}, {'*', '0', '#'}};
    int a = cap / 8, b = cap % 8;
    int h = s_hang_cua[a] >= 0 ? s_hang_cua[a] : s_hang_cua[b];
    int k = s_cot_cua[a] >= 0 ? s_cot_cua[a] : s_cot_cua[b];
    return (h >= 0 && h < 4 && k >= 0 && k < 3 && !(s_hang_cua[a] >= 0 && s_hang_cua[b] >= 0)) ? ban[h][k] : '?';
}

// ======== Còi: kêu theo nhịp bằng bộ định giờ, nên không làm chậm việc khác ========
static std::atomic<int> s_coi_nua{0}, s_coi_nhip{1};  // số nửa nhịp còn lại, mỗi nửa dài bao nhiêu lần 20 ms
static std::atomic<bool> s_bao_dong{false};
static std::atomic<int64_t> s_bao_dong_het{0};
static std::atomic<uint32_t> s_coi_lan{0};  // số lần chân còi lên 1, để kiểm tra từ xa

static void coi_buoc(void *)
{
    static int dem = 0;
    static bool dang_keu = false;
    bool truoc = dang_keu;
    if (s_coi_nua == 0 && !s_bao_dong && (!dang_keu || dem > 0)) {
        dem = 0;  // hết việc hoặc vừa bị tắt giữa chừng
        dang_keu = false;
    } else if (dem > 0 && --dem > 0) {
        return;
    } else if (s_coi_nua > 0) {
        dang_keu = !dang_keu;
        s_coi_nua--;
        dem = s_coi_nhip;
    } else {
        dang_keu = s_bao_dong && !dang_keu;
        dem = 10;
    }
    if (dang_keu && !truoc) {
        s_coi_lan++;
    }
    gpio_set_level(COI, dang_keu);
}

static void coi_im()
{
    s_bao_dong = false;
    s_coi_nua = 0;
}

void tai_cho::keu(int lan, int ms)
{
    s_coi_nhip = std::max(1, ms / 20);
    s_coi_nua = lan * 2;  // mỗi tiếng gồm một nửa kêu, một nửa nghỉ
}

void tai_cho::bao_dong(bool bat)
{
    s_bao_dong_het = bay_gio() + COI_TU_TAT_MS;
    s_bao_dong = bat;
    if (!bat) {
        coi_im();
    }
}

// ======== LCD: thông báo, màn hình nền, đăng ký vân tay ========
struct ThongBao {
    std::string d1, d2a, d2b;
    int64_t tu = 0, het = 0;
};
static ThongBao s_thong_bao;
static std::string s_nen[2] = {"Dang khoi dong", ""};
static std::string s_dk[2];  // hướng dẫn đăng ký vân tay
static bool s_dk_co = false;

void tai_cho::hien(const std::string &dong1, const std::string &dong2, int ms, const std::string &dong2b)
{
    std::lock_guard k(s_khoa);
    s_thong_bao = {dong1, dong2, dong2b, bay_gio(), bay_gio() + ms};
}

void tai_cho::dat_nen(const std::string &dong1, const std::string &dong2)
{
    std::lock_guard k(s_khoa);
    s_nen[0] = dong1;
    s_nen[1] = dong2;
}

// ======== Có người, PIR, đèn ========
static std::atomic<int64_t> s_co_nguoi_luc{-10000000};
static std::atomic<int> s_den_tat_sau_s{30}, s_pir_ket_sau_s{120};
static std::atomic<bool> s_den{false};
// Nút BOOT trên bo bật/tắt đèn bằng tay. Hết người (đủ denTatSau giây không có ai) thì tự về chế độ tự động theo PIR.
enum CheDoDen { TU_DONG, BAT_TAY, TAT_TAY };
static std::atomic<int> s_che_do_den{TU_DONG};
static std::atomic<const char *> s_pir{"lam_nong"};

void tai_cho::co_nguoi() { s_co_nguoi_luc = bay_gio(); }

void tai_cho::dat_thoi_gian(int den_tat_sau_s, int pir_ket_sau_s)
{
    s_den_tat_sau_s = den_tat_sau_s;
    s_pir_ket_sau_s = pir_ket_sau_s;
}

bool tai_cho::den_bat() { return s_den; }
const char *tai_cho::che_do_den()
{
    int c = s_che_do_den;
    return c == BAT_TAY ? "bat_tay" : c == TAT_TAY ? "tat_tay" : "tu_dong";
}
bool tai_cho::pir_muc() { return gpio_get_level(PIR); }
const char *tai_cho::pir() { return s_pir; }

// ======== Task tai_cho: phím, nút xanh, PIR, đèn, LCD ========
static QueueHandle_t s_phim_gia;
static std::string s_nhap;  // các số đang nhập, chỉ task tai_cho dùng
static int64_t s_lan_phim = 0, s_quet_tu = 0;
static bool s_dang_quet = false;
static std::atomic<uint32_t> s_so_lan_phim{0}, s_so_lan_nut{0};

static void bao(tai_cho::Tin tin, int so = 0, std::string chu = "")
{
    if (s_bao) {
        s_bao(tin, so, std::move(chu));
    }
}

static void lam_phim(char p)
{
    switch (p) {
    case '*':
        if (s_nhap.empty()) {
            bao(tai_cho::Tin::QUET);
        } else {
            s_nhap.pop_back();
        }
        break;
    case '#':
        if (s_nhap.empty()) {
            bao(tai_cho::Tin::DONG_CUA);
        } else {
            bao(tai_cho::Tin::MAT_KHAU, 0, s_nhap);
            s_nhap.clear();
        }
        break;
    default:
        if (p >= '0' && p <= '9' && s_nhap.size() < NHAP_TOI_DA) {
            s_nhap += p;
        }
    }
}

// Lúc vừa bấm: kêu, ghi có người, bỏ thông báo đang hiện để thấy ngay việc đang nhập
static void vua_bam()
{
    s_so_lan_phim++;
    tai_cho::keu(1, 40);
    tai_cho::co_nguoi();
    s_lan_phim = bay_gio();
    std::lock_guard k(s_khoa);
    s_thong_bao.het = 0;
}

// Quét mỗi 20 ms. Phím được nhận khi đọc giống nhau 3 lần liền. # làm việc lúc thả, để còn biết giữ 3 giây (xem IP).
static void quet_phim()
{
    static int truoc = -1, giong = 0, tha = 0;
    static bool dang_giu = false, da_xem_ip = false;
    static char phim = 0;
    static int64_t giu_tu = 0;
    int c = quet_cap();
    if (!dang_giu) {
        giong = (c >= 0 && c == truoc) ? giong + 1 : 0;
        truoc = c;
        if (giong < 2) {
            return;
        }
        dang_giu = true;
        tha = 0;
        da_xem_ip = false;
        giu_tu = bay_gio();
        phim = ten_phim(c);
        if (phim == '?') {
            ESP_LOGW(TAG, "Bàn phím: cặp chân P%d-P%d không có trong sơ đồ", c / 8, c % 8);
            return;  // chưa có sơ đồ phím hoặc dây lạ
        }
        ESP_LOGI(TAG, "Bàn phím: %s", phim == '*' ? "*" : phim == '#' ? "#" : "một số");  // không in số, vì là mật khẩu
        vua_bam();
        if (phim != '#') {
            lam_phim(phim);
        }
        return;
    }
    if (c >= 0) {
        tha = 0;
        if (phim == '#' && !da_xem_ip && s_nhap.empty() && bay_gio() - giu_tu >= GIU_XEM_IP_MS) {
            da_xem_ip = true;
            tai_cho::keu(1, 40);
            bao(tai_cho::Tin::XEM_IP);
        }
        return;
    }
    if (++tha >= 3) {
        dang_giu = false;
        giong = 0;
        truoc = -1;
        if (phim == '#' && !da_xem_ip) {
            lam_phim('#');
        }
    }
}

// Nút xanh nối GND: chỉ để tắt còi
static void nut_xanh()
{
    static int giong = 0;
    static bool bam = false;
    static int64_t bam_tu = 0;
    bool muc = !gpio_get_level(NUT_XANH);
    giong = muc != bam ? giong + 1 : 0;
    if (giong < 3) {
        return;
    }
    bam = muc;
    giong = 0;
    if (bam) {
        bam_tu = bay_gio();
        s_so_lan_nut++;
        if (s_bao_dong || s_coi_nua > 0) {
            ESP_LOGI(TAG, "Nút xanh: tắt còi");
            coi_im();
        }
    } else {
        ESP_LOGI(TAG, "Nút xanh: thả, đã giữ %d ms", (int)(bay_gio() - bam_tu));
    }
}

// Nút BOOT trên bo ESP32-S3 (GPIO 0, có điện trở kéo lên trên bo): bấm để bật/tắt đèn.
// Chỉ đọc sau khi bo đã chạy; giữ BOOT lúc cắm điện hay bấm RST thì bo vào chế độ nạp, như mọi bo ESP32.
static void nut_boot()
{
    static int giong = 0;
    static bool bam = false;
    bool muc = !gpio_get_level(NUT_BOOT);
    giong = muc != bam ? giong + 1 : 0;
    if (giong < 3) {
        return;
    }
    bam = muc;
    giong = 0;
    if (!bam) {
        return;
    }
    if (s_den) {
        s_che_do_den = TAT_TAY;
        ESP_LOGI(TAG, "Nút BOOT: tắt đèn (tự bật lại theo PIR khi người đã đi)");
        tai_cho::hien("Den: TAT", "BOOT de bat lai", 2000);
    } else {
        s_che_do_den = BAT_TAY;
        tai_cho::co_nguoi();
        ESP_LOGI(TAG, "Nút BOOT: bật đèn");
        tai_cho::hien("Den: BAT", "BOOT de tat", 2000);
    }
}

static void cam_bien()
{
    static int64_t len_tu = -1;  // lúc PIR lên 1, -1 khi đang ở 0
    int64_t t = bay_gio();
    bool muc = gpio_get_level(PIR);
    len_tu = !muc ? -1 : len_tu < 0 ? t : len_tu;
    const char *pir = s_pir;
    if (t < PIR_LAM_NONG_MS) {
        pir = "lam_nong";
    } else if (!strcmp(pir, "ket")) {
        pir = muc ? "ket" : "ok";  // bỏ qua PIR cho tới khi về 0
    } else if (muc && t - len_tu > s_pir_ket_sau_s * 1000LL) {
        pir = "ket";
        ESP_LOGW(TAG, "PIR giữ mức 1 quá %d giây: coi như kẹt", (int)s_pir_ket_sau_s);
    } else {
        pir = "ok";
        if (muc) {
            tai_cho::co_nguoi();
        }
    }

    bool quet = camera::dang_quet();
    if (quet && !s_dang_quet) {
        s_quet_tu = t;
    }
    s_dang_quet = quet;
    bool dk;
    {
        std::lock_guard k(s_khoa);
        dk = s_dk_co;
    }
    if (!s_nhap.empty() || quet || dk) {
        tai_cho::co_nguoi();  // đang quét, đang nhập phím, đang đăng ký: giữ đèn
    }
    if (!s_nhap.empty() && t - s_lan_phim > BO_NHAP_SAU_MS) {
        s_nhap.clear();
    }
    bool den = t - s_co_nguoi_luc < s_den_tat_sau_s * 1000LL;  // theo PIR, phím, vân tay
    if (!den && s_che_do_den != TU_DONG) {
        s_che_do_den = TU_DONG;  // người đã đi: lần sau có người thì đèn lại tự bật
        ESP_LOGI(TAG, "Đèn: về chế độ tự động theo PIR");
    }
    if (s_che_do_den == TAT_TAY && !quet && !camera::dang_dang_ky()) {
        den = false;  // tắt bằng nút BOOT; riêng lúc quét hay đăng ký khuôn mặt vẫn bật để camera đủ sáng
    }
    gpio_set_level(DEN, den);
    if (s_bao_dong && t > s_bao_dong_het) {
        ESP_LOGI(TAG, "Còi báo động tự tắt sau 60 giây");
        coi_im();
    }
    if (den != s_den || strcmp(pir, s_pir)) {
        s_den = den;
        s_pir = pir;
        bao(tai_cho::Tin::DOI_TRANG_THAI);
    }
}

static void ve_lcd()
{
    int64_t t = bay_gio();
    std::string d1, d2;
    {
        std::lock_guard k(s_khoa);
        if (s_dk_co) {
            d1 = s_dk[0];
            d2 = s_dk[1];
        } else if (t < s_thong_bao.het) {
            d1 = s_thong_bao.d1;
            d2 = !s_thong_bao.d2b.empty() && (t - s_thong_bao.tu) / 1500 % 2 ? s_thong_bao.d2b : s_thong_bao.d2a;
        } else if (!s_nhap.empty()) {
            d1 = "Mat khau:";
            d2 = std::string(s_nhap.size(), '*');
        } else if (s_dang_quet) {
            char s[17];
            snprintf(s, sizeof(s), "Con %d giay", (int)std::max<int64_t>(0, (QUET_MS - (t - s_quet_tu) + 999) / 1000));
            d1 = "Nhin thang";
            d2 = s;
        } else {
            d1 = s_nen[0];
            d2 = s_nen[1];
        }
    }
    lcd_dong(0, d1);
    lcd_dong(1, d2);
}

static void tai_cho_task(void *)
{
    int64_t lan_tim = bay_gio(), lan_phim = 0;
    while (true) {
        int64_t t = bay_gio();
        if ((!s_lcd_co || !s_phim_co) && t - lan_tim > 3000) {
            i2c_tim();
            lan_tim = t;
        }
        if (t - lan_phim >= 20) {
            quet_phim();
            lan_phim = t;
        }
        char g;
        while (xQueueReceive(s_phim_gia, &g, 0)) {
            vua_bam();
            lam_phim(g);
        }
        nut_xanh();
        nut_boot();
        cam_bien();
        ve_lcd();
        cho_ms(10);
    }
}

void tai_cho::gia_lap_phim(char phim)
{
    if (s_phim_gia) {
        xQueueSend(s_phim_gia, &phim, pdMS_TO_TICKS(100));
    }
}

// ======== Task vân tay ========
struct LenhVt {
    enum Loai { DANG_KY, XOA } loai;
    int o;
    char ma[12];
};
static QueueHandle_t s_lenh_vt;
static std::atomic<bool> s_vt_co{false}, s_vt_ban{false};
static std::atomic<int> s_so_mau{-1}, s_suc_chua{0};
static std::mutex s_khoa_bang;
static uint8_t s_bang_mau[64];  // ô 0..511, đọc lại sau khi tìm thấy cảm biến, đăng ký, xóa

static void doc_bang_mau()
{
    uint8_t b[64] = {}, t[32];
    for (int trang = 0; trang < 2 && trang * 256 < van_tay::suc_chua; trang++) {
        if (!van_tay::doc_bang(trang, t)) {
            return;  // giữ bảng cũ
        }
        memcpy(b + trang * 32, t, 32);
    }
    std::lock_guard k(s_khoa_bang);
    memcpy(s_bang_mau, b, sizeof(b));
}

bool tai_cho::o_co_mau(int o)
{
    if (o < 0 || o >= 512) {
        return false;
    }
    std::lock_guard k(s_khoa_bang);
    return s_bang_mau[o / 8] >> (o % 8) & 1;
}

bool tai_cho::van_tay_co() { return s_vt_co; }
int tai_cho::suc_chua() { return s_vt_co ? (int)s_suc_chua : 0; }

bool tai_cho::dang_ky_van_tay(int o, const std::string &ma)
{
    if (!s_vt_co || o < 0 || o >= s_suc_chua || s_vt_ban.exchange(true)) {
        return false;
    }
    LenhVt l = {LenhVt::DANG_KY, o, {}};
    strlcpy(l.ma, ma.c_str(), sizeof(l.ma));
    if (xQueueSend(s_lenh_vt, &l, pdMS_TO_TICKS(100)) != pdTRUE) {
        s_vt_ban = false;
        return false;
    }
    return true;
}

void tai_cho::xoa_van_tay(int o)
{
    LenhVt l = {LenhVt::XOA, o, {}};
    if (xQueueSend(s_lenh_vt, &l, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGW(TAG, "Vân tay: hàng lệnh đầy, không xóa được ô %d", o);
    }
}

// Đăng ký: chụp lần 1, nhấc tay, chụp lần 2, ghép, lưu vào ô. Mỗi bước gọi một lần sau khi chụp ảnh.
class DangKyVt {
public:
    bool dang_chay() const { return m_buoc > 0; }

    void bat_dau(const LenhVt &l)
    {
        m_o = l.o;
        m_ma = l.ma;
        m_han = bay_gio() + DANG_KY_MS;
        m_buoc = 1;
        ESP_LOGI(TAG, "Đăng ký vân tay %s vào ô %d", m_ma.c_str(), m_o);
        hien("Dat ngon tay");
    }

    // m: kết quả chụp ảnh, 0 là có ngón tay, 2 là không có. Trả về true khi vừa xong.
    bool buoc(int m)
    {
        if (bay_gio() > m_han) {
            return xong("het_gio_cho", "het gio");
        }
        if (m_buoc == 1 && m == 0 && van_tay::trich(1) == 0) {
            int o = 0, diem = 0;
            if (van_tay::tim_khop(o, diem) == 0 && o != m_o) {
                // Một ngón ở hai ô thì không biết là ai: quản trị viên đang đăng ký cho người này, nên bỏ ô cũ
                // (thường là mẫu thử cũ hoặc mẫu không thuộc nhân viên nào)
                ESP_LOGW(TAG, "Vân tay: ngón này đã có ở ô %d, xóa ô đó để lưu vào ô %d", o, m_o);
                if (van_tay::xoa(o) != 0) {
                    return xong("sai", "Khong xoa duoc");
                }
            }
            tai_cho::keu(1, 60);
            hien("Nhac tay ra");
            m_buoc = 2;
        } else if (m_buoc == 2 && m == 2) {
            tai_cho::keu(1, 60);
            hien("Dat lai ngon do");
            m_buoc = 3;
        } else if (m_buoc == 3 && m == 0 && van_tay::trich(2) == 0) {
            if (van_tay::ghep() != 0) {
                return xong("sai", "Hai lan khac nhau");
            }
            if (van_tay::luu(m_o) != 0) {
                return xong("sai", "Khong luu duoc");
            }
            return xong("thanh_cong", "");
        }
        return false;
    }

    bool xong(const char *ket_qua, const char *ly_do)
    {
        ESP_LOGI(TAG, "Đăng ký vân tay %s: %s %s", m_ma.c_str(), ket_qua, ly_do);
        m_buoc = 0;
        {
            std::lock_guard k(s_khoa);
            s_dk_co = false;
        }
        s_vt_ban = false;
        // Lý do đi sau dấu |, để task chính hiện lên LCD
        bao(tai_cho::Tin::DANG_KY_XONG, m_o, std::string(ket_qua) + "|" + ly_do);
        return true;
    }

private:
    void hien(const char *buoc)
    {
        std::lock_guard k(s_khoa);
        s_dk[0] = "Dang ky " + m_ma;
        s_dk[1] = buoc;
        s_dk_co = true;
    }

    int m_buoc = 0, m_o = 0;
    std::string m_ma;
    int64_t m_han = 0;
};

// TX của cảm biến có điện thì luôn giữ mức 1 khi rảnh. Kéo nhẹ xuống rồi lên: đổi theo cả hai lần là dây hở.
static const char *muc_chan_rx()
{
    gpio_set_direction(van_tay::RX, GPIO_MODE_INPUT);
    gpio_set_pull_mode(van_tay::RX, GPIO_PULLDOWN_ONLY);
    cho_ms(2);
    int a = gpio_get_level(van_tay::RX);
    gpio_set_pull_mode(van_tay::RX, GPIO_PULLUP_ONLY);
    cho_ms(2);
    int b = gpio_get_level(van_tay::RX);
    gpio_set_pull_mode(van_tay::RX, GPIO_FLOATING);
    return a != b ? "hở (dây chưa nối tới)" : a ? "ở mức 1: cảm biến có điện, xem lại dây trắng GPIO 42" : "ở mức 0: cảm biến không có điện hoặc dây cam chập GND";
}

static void van_tay_task(void *)
{
    DangKyVt dk;
    int64_t lan_tim = -100000;
    int loi_lien = 0;
    bool cho_nhac = false, da_bao_mat = false;
    int64_t nghi_den = 0;  // vừa đăng ký xong: chưa chấm công, để lần đặt tay tiếp theo không bị tính nhầm
    while (true) {
        int64_t t = bay_gio();
        LenhVt l;
        if (!s_vt_co) {
            if (t - lan_tim >= 10000) {  // không thấy cảm biến: dò lại mỗi 10 giây
                lan_tim = t;
                if (van_tay::tim()) {
                    s_suc_chua = van_tay::suc_chua;
                    s_so_mau = van_tay::so_mau();
                    doc_bang_mau();
                    s_vt_co = true;
                    loi_lien = 0;
                    da_bao_mat = false;
                    ESP_LOGI(TAG, "Vân tay: tốc độ %d%s, chứa được %d mẫu, đang có %d mẫu", van_tay::toc_do, van_tay::dao_day ? ", dây TX/RX đảo" : "",
                             (int)s_suc_chua, (int)s_so_mau);
                } else if (!da_bao_mat) {
                    da_bao_mat = true;
                    ESP_LOGW(TAG, "Vân tay: cảm biến không trả lời, dò lại mỗi 10 giây. GPIO 39 (dây cam) %s", muc_chan_rx());
                }
            }
            while (!s_vt_co && xQueueReceive(s_lenh_vt, &l, 0)) {
                ESP_LOGW(TAG, "Vân tay: không có cảm biến, bỏ lệnh %s ô %d", l.loai == LenhVt::XOA ? "xóa" : "đăng ký", l.o);
                if (l.loai == LenhVt::DANG_KY) {
                    s_vt_ban = false;
                    bao(tai_cho::Tin::DANG_KY_XONG, l.o, "sai|Van tay loi");
                }
            }
            if (!s_vt_co) {
                cho_ms(250);
                continue;
            }
        }
        if (!dk.dang_chay() && xQueueReceive(s_lenh_vt, &l, 0)) {
            if (l.loai == LenhVt::XOA) {
                int m = van_tay::xoa(l.o);
                s_so_mau = van_tay::so_mau();
                doc_bang_mau();
                ESP_LOGI(TAG, "Vân tay: xóa ô %d %s, còn %d mẫu", l.o, m == 0 ? "xong" : "LỖI", (int)s_so_mau);
            } else {
                dk.bat_dau(l);
                tai_cho::keu(1, 60);
            }
        }
        int m = van_tay::chup();
        if (m < 0) {
            if (++loi_lien >= 3) {
                ESP_LOGW(TAG, "Vân tay: mất kết nối");
                s_vt_co = van_tay::co = false;
                lan_tim = bay_gio();
                if (dk.dang_chay()) {
                    dk.xong("sai", "Van tay loi");
                }
            }
            cho_ms(250);
            continue;
        }
        loi_lien = 0;
        if (dk.dang_chay()) {
            if (dk.buoc(m)) {
                cho_nhac = true;  // ngón tay còn trên cảm biến thì không được tính là chấm công
                nghi_den = bay_gio() + 3000;
                s_so_mau = van_tay::so_mau();
                doc_bang_mau();
            }
            cho_ms(150);
            continue;
        }
        if (cho_nhac) {
            cho_nhac = m != 2;  // một lần đặt chỉ sinh một sự kiện
            if (!cho_nhac && nghi_den) {
                nghi_den = bay_gio() + 3000;  // đếm 3 giây từ lúc nhấc tay sau khi đăng ký
            }
        } else if (nghi_den && bay_gio() < nghi_den) {
            // vừa đăng ký xong: bỏ qua, LCD còn đang báo kết quả đăng ký
        } else if (m == 0) {
            nghi_den = 0;
            tai_cho::co_nguoi();
            int o = 0, diem = 0;
            int k = van_tay::trich(1) == 0 ? van_tay::tim_khop(o, diem) : -1;
            if (k == 0 || k == 9) {  // 9: không có trong bộ nhớ; lỗi khác là ảnh xấu, chụp lại
                cho_nhac = true;
                ESP_LOGI(TAG, "Vân tay: %s ô %d, điểm %d", k == 0 ? "khớp" : "không khớp", k == 0 ? o : -1, diem);
                bao(tai_cho::Tin::VAN_TAY, k == 0 ? o : -1);
            }
        }
        cho_ms(250);
    }
}

// ======== Khởi động, trạng thái ========
void tai_cho::khoi_dong(HamBao bao)
{
    s_bao = bao;
    for (gpio_num_t c : {COI, DEN}) {
        gpio_reset_pin(c);
        gpio_set_level(c, 0);  // tắt trước rồi mới bật chế độ ra, để không kêu hay nháy lúc đầu
        gpio_set_direction(c, GPIO_MODE_INPUT_OUTPUT);  // đọc lại được mức đang ra, cho lệnh tt
    }
    gpio_reset_pin(PIR);
    gpio_set_direction(PIR, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIR, GPIO_PULLDOWN_ONLY);
    gpio_reset_pin(NUT_XANH);
    gpio_set_direction(NUT_XANH, GPIO_MODE_INPUT);
    gpio_set_pull_mode(NUT_XANH, GPIO_PULLUP_ONLY);
    gpio_reset_pin(NUT_BOOT);
    gpio_set_direction(NUT_BOOT, GPIO_MODE_INPUT);
    gpio_set_pull_mode(NUT_BOOT, GPIO_PULLUP_ONLY);

    esp_timer_handle_t h;
    esp_timer_create_args_t a = {};
    a.callback = coi_buoc;
    a.name = "coi";
    ESP_ERROR_CHECK(esp_timer_create(&a, &h));
    ESP_ERROR_CHECK(esp_timer_start_periodic(h, 20000));

    esp_log_level_set("i2c.master", ESP_LOG_NONE);  // dò LCD lúc chưa cắm thì thư viện in lỗi mỗi lần
    i2c_master_bus_config_t bc = {};
    bc.i2c_port = I2C_NUM_0;  // camera dùng cổng I2C 1
    bc.sda_io_num = SDA;
    bc.scl_io_num = SCL;
    bc.clk_source = I2C_CLK_SRC_DEFAULT;
    bc.glitch_ignore_cnt = 7;
    bc.flags.enable_internal_pullup = true;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &s_bus));
    i2c_tim();
    s_so_do_co = doc_so_do();
    if (!s_lcd_co) {
        ESP_LOGW(TAG, "LCD: không thấy, dò lại mỗi 3 giây");
    }
    if (!s_phim_co) {
        ESP_LOGW(TAG, "Bàn phím: không thấy PCF8574, dò lại mỗi 3 giây");
    }
    if (!s_so_do_co) {
        ESP_LOGW(TAG, "Bàn phím: chưa có sơ đồ phím (NVS thu_phim)");
    }
    ve_lcd();  // "Dang khoi dong" ngay lúc bật

    s_phim_gia = xQueueCreate(16, sizeof(char));
    s_lenh_vt = xQueueCreate(4, sizeof(LenhVt));
    // Ngăn xếp để ở PSRAM, dành RAM trong cho TLS và camera. Được, vì hai task này không ghi flash.
    xTaskCreateWithCaps(tai_cho_task, "tai_cho", 4096, nullptr, 5, &s_task_tai_cho, MALLOC_CAP_SPIRAM);
    // Ưu tiên 6, cao hơn task nhận diện mặt (5): cảm biến chỉ chờ trả lời vài trăm ms, bị chiếm CPU lâu hơn thì coi như mất
    xTaskCreateWithCaps(van_tay_task, "van_tay", 4096, nullptr, 6, &s_task_van_tay, MALLOC_CAP_SPIRAM);
}

std::string tai_cho::trang_thai_json()
{
    char d[2][17];
    {
        std::lock_guard k(s_khoa);
        memcpy(d, s_hien, sizeof(d));
    }
    for (auto &dong : d) {
        for (char &c : dong) {
            c = c == '"' || c == '\\' ? ' ' : c;
        }
    }
    char s[420];
    snprintf(s, sizeof(s),
             "\"lcd\":%s,\"banPhim\":%s,\"soDoPhim\":%s,\"vanTay\":%s,\"soMau\":%d,\"sucChua\":%d,\"pir\":\"%s\",\"pirMuc\":%d,\"den\":%s,\"denCheDo\":\"%s\",\"denMuc\":%d,"
             "\"baoDong\":%s,\"coiLan\":%u,\"phimLan\":%u,\"nutXanhLan\":%u,\"nutXanhMuc\":%d,\"nganXep\":[%u,%u],\"lcdChu\":[\"%s\",\"%s\"]",
             s_lcd_co ? "true" : "false", s_phim_co ? "true" : "false", s_so_do_co ? "true" : "false", s_vt_co ? "true" : "false", (int)s_so_mau, tai_cho::suc_chua(),
             (const char *)s_pir, gpio_get_level(PIR), s_den ? "true" : "false", tai_cho::che_do_den(), gpio_get_level(DEN), s_bao_dong ? "true" : "false", (unsigned)s_coi_lan,
             (unsigned)s_so_lan_phim, (unsigned)s_so_lan_nut, !gpio_get_level(NUT_XANH), (unsigned)uxTaskGetStackHighWaterMark(s_task_tai_cho),
             (unsigned)uxTaskGetStackHighWaterMark(s_task_van_tay), d[0], d[1]);
    return s;
}
