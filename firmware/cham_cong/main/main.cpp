#include "bang_o.hpp"
#include "bo_dau.hpp"
#include "cJSON.h"
#include "camera.hpp"
#include "cua.hpp"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi_types.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hang_doi.hpp"
#include "kho.hpp"
#include "mang.hpp"
#include "nvs_flash.h"
#include "tai_cho.hpp"
#include "thiet_bi.hpp"
#include "usb_vao.hpp"
#include "web.hpp"
#include <cstdlib>
#include <atomic>
#include <cstring>
#include <ctime>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <sys/time.h>
#include <vector>

static const char *TAG = "cham_cong";
static constexpr int64_t NHIP_TRANG_THAI_MS = 60 * 1000;
static constexpr int64_t CHO_XAC_NHAN_MS = 20 * 1000;
static constexpr int64_t NHIP_LCD_MS = 500;
static constexpr int64_t BAO_TAI_CHO_CACH_MS = 2000;  // trạng thái đèn, PIR gửi cách nhau ít nhất từng ấy
static const std::string CHU_DE = "v1/devices/me/";

// Việc do các task khác (mạng, USB, camera, trang web) nhờ task chính làm, vì ThietBi và hàng đợi chỉ dùng được ở đó.
using Viec = std::function<void()>;

static QueueHandle_t s_viec;
static ThietBi *s_tb;
static HangDoi s_hang_doi;
static bool s_noi = false;
static bool s_da_cai_mang = false;

static int64_t dong_ho_ms()
{
    return esp_timer_get_time() / 1000;
}

static int64_t gio_ms()
{
    timeval t;
    gettimeofday(&t, nullptr);
    int64_t ms = (int64_t)t.tv_sec * 1000 + t.tv_usec / 1000;
    return ms >= TS_HOP_LE ? ms : 0;
}

static bool nho_lam(Viec viec)
{
    auto *p = new Viec(std::move(viec));
    // Có thời hạn: task MQTT giữ khóa khi gọi vào đây, chờ mãi thì task chính không gửi được gì.
    if (xQueueSend(s_viec, &p, pdMS_TO_TICKS(500)) != pdTRUE) {
        ESP_LOGE(TAG, "Task chính quá tải, bỏ một việc");
        delete p;
        return false;
    }
    return true;
}

// Nhờ task chính làm rồi chờ kết quả. Trả về chuỗi rỗng khi quá 8 giây.
static std::string hoi(std::function<std::string()> ham)
{
    struct Cho {
        SemaphoreHandle_t xong = xSemaphoreCreateBinary();
        std::string kq;
        ~Cho() { vSemaphoreDelete(xong); }
    };
    auto cho = std::make_shared<Cho>();
    bool ok = nho_lam([cho, ham = std::move(ham)] {
        cho->kq = ham();
        xSemaphoreGive(cho->xong);
    });
    return ok && xSemaphoreTake(cho->xong, pdMS_TO_TICKS(8000)) ? cho->kq : "";
}

// Bản chép của vài thông tin cho trang camera, để trang hỏi liên tục mà không phải chờ task chính.
static std::mutex s_khoa_bang;
static std::string s_bang_nv = "{}", s_bang_sk = "null";
static std::atomic<bool> s_khoa_web{false};  // bản chép của tb.dang_khoa() cho màn hình camera

// --- LCD và còi theo sự kiện (thiet_ke_chuc_nang.md mục 6). ThietBi không biết LCD: mọi thứ suy ra từ sự kiện nó gửi ---

static int s_sai_toi_da = 3;    // soLanSaiToiDa trong cauHinh, chỉ để hiện "Sai 1/3"
static std::string s_dk_mat;    // mã đang đăng ký khuôn mặt, để hiện hướng dẫn trên LCD
static std::string s_ly_do_dk;  // lý do đăng ký vân tay không được, do tai_cho báo

static std::string ten_lcd(const std::string &ma)
{
    if (ma == "ADMIN") {
        return "Quan tri vien";
    }
    auto i = s_tb->nhan_vien().find(ma);
    return bo_dau(i != s_tb->nhan_vien().end() ? i->second : ma);
}

static const char *chu_gio_cong(const char *g)
{
    return !strcmp(g, "di_muon") ? "Di muon" : !strcmp(g, "ve_som") ? "Ve som" : !strcmp(g, "dung_gio") ? "Dung gio" : "";
}

static void phan_hoi(const SuKien &sk)
{
    const std::string ma = sk.ma_nv, kq = sk.ket_qua, loai = sk.su_kien;
    if (loai == "khoa_thiet_bi") {
        tai_cho::hien("THIET BI BI KHOA", "Goi quan tri", 3000);
        tai_cho::bao_dong(true);
    } else if (loai == "mo_khoa_thiet_bi") {
        tai_cho::bao_dong(false);
        tai_cho::hien("Da mo khoa", "", 3000);
        tai_cho::keu(1, 100);
    } else if (loai == "dang_ky") {
        bool ok = kq == "thanh_cong";
        tai_cho::hien("Dang ky " + ma, ok ? "Xong" : kq == "het_gio_cho" ? "Het gio" : s_ly_do_dk.empty() ? "Khong duoc" : s_ly_do_dk, 3000);
        tai_cho::keu(ok ? 1 : 3, ok ? 300 : 80);
        s_ly_do_dk.clear();
    } else if (loai == "dieu_khien") {
        tai_cho::hien(ma == "ADMIN" ? "Da dong cua" : "Da xoa " + ma, "", 2000);
    } else if (kq == "thanh_cong") {
        if (!cua::ket_noi()) {
            tai_cho::hien("Loi khoa cua", "Thu lai", 4000);  // vẫn đã chấm công
            tai_cho::keu(2, 100);
        } else {
            tai_cho::hien("Xin chao", ten_lcd(ma), 4000, chu_gio_cong(sk.gio_cong));
            tai_cho::keu(1, 100);
        }
    } else if (kq == "tu_choi_ngoai_lich") {
        tai_cho::hien(ten_lcd(ma), "Ngoai lich", 3000);
        tai_cho::keu(1, 800);
    } else if (kq == "tu_choi_chua_co_gio") {
        tai_cho::hien("Chua co gio", ten_lcd(ma), 3000);
        tai_cho::keu(1, 800);
    } else if (kq == "tu_choi_dang_khoa") {
        tai_cho::hien("THIET BI BI KHOA", "Goi quan tri", 3000);
    } else if (kq == "het_gio_cho") {
        tai_cho::hien("Khong thay mat", "", 3000);
    } else if (kq == "sai") {
        std::string pt = sk.phuong_thuc, n;
        kho::doc("sai", n);  // ThietBi ghi bộ đếm sai trước khi gửi sự kiện
        char d2[17];
        snprintf(d2, sizeof(d2), "Sai %d/%d", atoi(n.c_str()), s_sai_toi_da);
        tai_cho::hien(pt == "khuon_mat" ? "Khong nhan ra" : pt == "van_tay" ? "Van tay sai" : "Sai mat khau", d2, 3000);
        tai_cho::keu(3, 80);
    }
}

class BoThat : public NenTang {
public:
    int64_t gio_ms() override { return ::gio_ms(); }
    int64_t dong_ho_ms() override { return ::dong_ho_ms(); }
    int rssi() override { return mang::rssi(); }

    bool doc(const std::string &ten, std::string &gia_tri) override { return kho::doc(ten.c_str(), gia_tri); }
    void ghi(const std::string &ten, const std::string &gia_tri) override { kho::ghi(ten.c_str(), gia_tri.data(), gia_tri.size()); }
    void xoa(const std::string &ten) override { kho::xoa(ten.c_str()); }

    void gui_su_kien(const SuKien &sk) override
    {
        ESP_LOGI(TAG, "#%lu %s %s %s %s %s", (unsigned long)sk.stt, sk.su_kien, sk.ma_nv[0] ? sk.ma_nv : "?", sk.phuong_thuc, sk.ket_qua, sk.gio_cong);
        s_hang_doi.them(sk);
        phan_hoi(sk);
        char s[160];
        snprintf(s, sizeof(s), "{\"stt\":%lu,\"maNV\":\"%s\",\"ketQua\":\"%s\",\"gioCong\":\"%s\"}", (unsigned long)sk.stt, sk.ma_nv, sk.ket_qua, sk.gio_cong);
        std::lock_guard k(s_khoa_bang);
        s_bang_sk = s;
    }

    // Trạng thái và thuộc tính gửi QoS 0: với QoS 1, thư viện MQTT gửi lại bản cũ sau khi nối lại
    // và giá trị cũ sẽ đè lên giá trị mới. Mỗi lần kết nối đã gửi lại toàn bộ nên không bị thiếu.
    void gui_trang_thai(const std::string &json) override
    {
        if (s_noi) {
            mang::phat(CHU_DE + "telemetry", json, 0);
        }
    }
    void gui_thuoc_tinh(const std::string &json) override
    {
        if (s_noi) {
            mang::phat(CHU_DE + "attributes", json, 0);
        }
    }

    // Cửa thật nằm ở bo khóa cửa WROOM (cua.cpp). Bo đó tự đóng sau tuKhoaSau + 2 giây kể cả khi lệnh DONG bị mất.
    void dat_cua(bool mo) override
    {
        ESP_LOGI(TAG, "Cửa %s", mo ? "mở" : "đóng");
        if (mo) {
            cua::mo(s_tb->tu_khoa_sau() + 2);
        } else {
            cua::dong();
        }
    }
    // Không có cảm biến (camera hoặc vân tay) thì lệnh đăng ký trả về "khong_ho_tro"
    bool bat_dau_dang_ky(const std::string &ma, const char *phuong_thuc) override
    {
        if (!strcmp(phuong_thuc, "khuon_mat")) {
            bool ok = camera::dang_ky(ma);
            if (ok) {
                s_dk_mat = ma;
            }
            return ok;
        }
        int o = bang_o::o_cua(ma, s_tb->nhan_vien(), tai_cho::suc_chua(), true);
        return !strcmp(phuong_thuc, "van_tay") && o >= 0 && tai_cho::dang_ky_van_tay(o, ma);
    }
    void xoa_sinh_trac(const std::string &ma) override
    {
        camera::xoa(ma);
        int o = bang_o::o_cua(ma, s_tb->nhan_vien(), tai_cho::suc_chua(), false);
        if (o >= 0) {
            tai_cho::xoa_van_tay(o);
        }
        bang_o::bo(ma);
    }
};

// --- gửi sự kiện: mỗi lần một cái, có xác nhận mới xóa khỏi hàng đợi ---

static std::string su_kien_json(const SuKien &sk)
{
    char s[320];
    snprintf(s, sizeof(s),
             "{\"ts\":%lld,\"values\":{\"stt\":%lu,\"suKien\":\"%s\",\"maNV\":\"%s\",\"phuongThuc\":\"%s\",\"ketQua\":\"%s\",\"gioCong\":\"%s\"}}",
             (long long)sk.ts, (unsigned long)sk.stt, sk.su_kien, sk.ma_nv, sk.phuong_thuc, sk.ket_qua, sk.gio_cong);
    return s;
}

class BoGui {
public:
    void ngat() { m_ma = -1; }

    void chay()
    {
        if (m_ma >= 0 && dong_ho_ms() - m_luc > CHO_XAC_NHAN_MS) {
            m_ma = -1;
        }
        if (!s_noi || m_ma >= 0 || s_hang_doi.rong() || s_hang_doi.dau().ts < TS_HOP_LE) {
            return;
        }
        m_stt = s_hang_doi.dau().stt;
        m_luc = dong_ho_ms();
        m_ma = mang::phat(CHU_DE + "telemetry", su_kien_json(s_hang_doi.dau()), 1);
    }

    void xac_nhan(int ma)
    {
        if (ma != m_ma) {
            return;
        }
        m_ma = -1;
        if (!s_hang_doi.rong() && s_hang_doi.dau().stt == m_stt) {
            s_hang_doi.xoa_dau();
        }
    }

private:
    int m_ma = -1;
    uint32_t m_stt = 0;
    int64_t m_luc = 0;
};

// --- cáp USB: cài đặt và lệnh thử, mỗi lệnh một dòng ---

static void tra_usb(const std::string &json)
{
    usb_vao::gui_dong("KQ " + json);
}

static void cai_dat(const cJSON *cd)
{
    auto lay = [&](const char *ten) -> std::optional<std::string> {
        const cJSON *o = cJSON_GetObjectItemCaseSensitive(cd, ten);
        return cJSON_IsString(o) ? std::optional<std::string>(o->valuestring) : std::nullopt;
    };
    auto ssid = lay("ssid"), mk_wifi = lay("matKhauWifi"), token = lay("token"), dc_cua = lay("cua");
    if (dc_cua && !ssid && !token) {  // chỉ đổi địa chỉ bo khóa cửa: không cần khởi động lại
        return tra_usb(dc_cua->size() <= 15 && cua::dat_dia_chi(*dc_cua) ? "{\"ok\":true}" : "{\"ok\":false,\"loi\":\"sai_tham_so\"}");
    }
    if ((ssid && (ssid->empty() || ssid->size() > 32)) || (mk_wifi && !mk_wifi->empty() && (mk_wifi->size() < 8 || mk_wifi->size() > 64)) ||
        (token && token->empty()) || bool(ssid) != bool(mk_wifi)) {
        return tra_usb("{\"ok\":false,\"loi\":\"sai_tham_so\"}");
    }
    bool ok = true;
    if (ssid) {
        ok = kho::ghi("wifi.ssid", ssid->data(), ssid->size()) && kho::ghi("wifi.mk", mk_wifi->data(), mk_wifi->size());
    }
    if (token) {
        ok = kho::ghi("token", token->data(), token->size()) && ok;
    }
    tra_usb(ok ? "{\"ok\":true}" : "{\"ok\":false,\"loi\":\"khong_ghi_duoc\"}");
    if (ok && (ssid || token)) {
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    }
}

static void bao_usb(ThietBi &tb)
{
    char s[640];
    std::string sai;
    kho::doc("sai", sai);
    snprintf(s, sizeof(s),
             "{\"cua\":{\"diaChi\":\"%s\",\"ketNoi\":%s,\"trangThai\":\"%s\"},\"ip\":\"%s\",\"rssi\":%d,\"mqtt\":%s,\"gio\":%lld,\"hangDoi\":%u,\"nhanVien\":%u,\"cuaMo\":%s,\"khoa\":%s,\"coMatKhauAdmin\":%s,\"daCaiMang\":%s,\"camera\":%s,\"ramTrong\":%u,\"ramThapNhat\":%u,\"nganXepConLai\":%u,\"soLanSai\":%d,",
             cua::dia_chi().c_str(), cua::ket_noi() ? "true" : "false", cua::trang_thai(), mang::dia_chi_ip().c_str(), mang::rssi(), s_noi ? "true" : "false", (long long)gio_ms(), (unsigned)s_hang_doi.so_luong(),
             (unsigned)tb.nhan_vien().size(), tb.cua_mo() ? "true" : "false", tb.dang_khoa() ? "true" : "false", tb.co_mat_khau_admin() ? "true" : "false", s_da_cai_mang ? "true" : "false", camera::san_sang() ? "true" : "false",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)uxTaskGetStackHighWaterMark(nullptr), atoi(sai.c_str()));
    tra_usb(s + std::string("\"taiCho\":{") + tai_cho::trang_thai_json() + "}}");
}

static void lenh_usb(ThietBi &tb, const std::string &dong)
{
    if (dong[0] == '{') {
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> goc(cJSON_Parse(dong.c_str()), cJSON_Delete);
        const cJSON *cd = cJSON_GetObjectItemCaseSensitive(goc.get(), "caiDat");
        return cJSON_IsObject(cd) ? cai_dat(cd) : tra_usb("{\"ok\":false,\"loi\":\"sai_tham_so\"}");
    }
    if (dong == "tt") {
        return bao_usb(tb);
    }
#if CONFIG_CHAM_CONG_LENH_THU
    if (dong == "quet") {
        return camera::san_sang() ? camera::quet() : tra_usb("{\"ok\":false,\"loi\":\"khong_co_camera\"}");
    }
    size_t cach = dong.find(' ');
    std::string lenh = dong.substr(0, cach), doi_so = cach == std::string::npos ? "" : dong.substr(cach + 1);
    if (lenh == "vt" || lenh == "mat") {
        return tb.cham_cong(doi_so, lenh == "vt" ? "van_tay" : "khuon_mat");
    }
    if (lenh == "sai") {
        return tb.cham_cong("", "van_tay");
    }
    if (lenh == "bp") {
        return tb.ban_phim(doi_so);
    }
    if (lenh == "phim") {  // phim 123456#: như bấm từng phím trên bàn phím thật
        for (char c : doi_so) {
            tai_cho::gia_lap_phim(c);
        }
        return tra_usb("{\"ok\":true}");
    }
    if (lenh == "mokhoa") {  // như lệnh moKhoaThietBi từ dashboard
        return tra_usb(tb.xu_ly_lenh("{\"method\":\"moKhoaThietBi\"}"));
    }
    if (lenh == "rpc") {  // rpc {"method":"dangKyVanTay","params":{"doiTuong":"NV03"}}: như lệnh từ dashboard
        return tra_usb(tb.xu_ly_lenh(doi_so));
    }
    if (lenh == "wifi") {  // wifi NV01 111222: như nhân viên dùng trang mở cửa
        size_t c = doi_so.find(' ');
        return tra_usb(tb.mo_cua_wifi(doi_so.substr(0, c), c == std::string::npos ? "" : doi_so.substr(c + 1)));
    }
#endif
    tra_usb("{\"ok\":false,\"loi\":\"khong_ho_tro\"}");
}

// --- bo khóa cửa ---

static void bao_cua()
{
    // Khóa mới của trạng thái (thiet_ke_chuc_nang.md mục 5.2); ThietBi không biết bo khóa cửa nên gửi riêng ở đây
    std::string json = std::string("{\"cuaKetNoi\":") + (cua::ket_noi() ? "true" : "false") + "}";
    if (s_noi) {
        mang::phat(CHU_DE + "telemetry", json, 0);
    }
}

// Lệnh mở cửa vừa gửi mà bo khóa cửa không trả lời: cua.cpp báo mất kết nối
static void khi_cua_doi()
{
    bao_cua();
    if (!cua::ket_noi() && s_tb->cua_mo()) {
        tai_cho::hien("Loi khoa cua", "Thu lai", 4000);
        tai_cho::keu(2, 100);
    }
}

// --- linh kiện tại cửa: bàn phím, vân tay, đèn, PIR, LCD ---

static int64_t s_luc_bao_tai_cho = -BAO_TAI_CHO_CACH_MS;
static bool s_cho_bao_tai_cho = false;

static void bao_tai_cho()
{
    s_cho_bao_tai_cho = false;
    if (s_noi) {
        s_luc_bao_tai_cho = dong_ho_ms();
        mang::phat(CHU_DE + "telemetry", std::string("{\"den\":") + (tai_cho::den_bat() ? "true" : "false") + ",\"pir\":\"" + tai_cho::pir() + "\"}", 0);
    }
}

// Nhân viên nào đã có khuôn mặt, vân tay: thuộc tính sinhTrac, gửi khi đổi (dashboard hiện ở bảng nhân viên).
// vanTay: số ô nếu có mẫu, false nếu chưa, null khi không thấy cảm biến.
static std::string s_sinh_trac_da_gui;

static void bao_sinh_trac(ThietBi &tb)
{
    if (!s_noi) {
        return;
    }
    std::string j = "{\"sinhTrac\":{";
    bool dau = true;
    for (const auto &[ma, ten] : tb.nhan_vien()) {
        std::string vt = "null";
        if (tai_cho::van_tay_co()) {
            int o = bang_o::o_cua(ma, tb.nhan_vien(), tai_cho::suc_chua(), false);
            vt = o >= 0 && tai_cho::o_co_mau(o) ? std::to_string(o) : "false";
        }
        j += std::string(dau ? "" : ",") + "\"" + ma + "\":{\"mat\":" + std::to_string(camera::so_mau(ma)) + ",\"vanTay\":" + vt + "}";
        dau = false;
    }
    j += "}}";
    if (j != s_sinh_trac_da_gui) {
        s_sinh_trac_da_gui = j;
        mang::phat(CHU_DE + "attributes", j, 1);
    }
}

static void tin_tai_cho(ThietBi &tb, tai_cho::Tin tin, int so, const std::string &chu)
{
    switch (tin) {
    case tai_cho::Tin::MAT_KHAU:
        return tb.ban_phim(chu);
    case tai_cho::Tin::QUET:
        if (!camera::san_sang()) {
            return tai_cho::hien("Khong co camera", "", 2000);
        }
        ESP_LOGI(TAG, "Phím *: bắt đầu quét khuôn mặt");
        return camera::quet();
    case tai_cho::Tin::DONG_CUA:
        // Đóng ngay ở bo khóa cửa. ThietBi vẫn đếm tới hết tuKhoaSau rồi mới báo "cua": "dong" (tối đa vài giây sau)
        if (tb.cua_mo() || !strcmp(cua::trang_thai(), "mo")) {
            cua::dong();
            tai_cho::hien("Dong cua", "", 2000);
        }
        return;
    case tai_cho::Tin::XEM_IP: {
        std::string ip = mang::dia_chi_ip();
        return tai_cho::hien("Dia chi IP", ip.empty() ? "Chua vao Wi-Fi" : ip, 5000);
    }
    case tai_cho::Tin::VAN_TAY:  // ô không thuộc ai thì mã rỗng, ThietBi tính là sai
        return tb.cham_cong(so >= 0 ? bang_o::ma_cua_o(so, tb.nhan_vien(), tai_cho::suc_chua()) : "", "van_tay");
    case tai_cho::Tin::DANG_KY_XONG: {
        size_t c = chu.find('|');
        s_ly_do_dk = c == std::string::npos ? "" : chu.substr(c + 1);
        return tb.ket_thuc_dang_ky(chu.substr(0, c).c_str());
    }
    case tai_cho::Tin::DOI_TRANG_THAI:
        s_cho_bao_tai_cho = true;
        return;
    }
}

static std::string gio_lcd()
{
    int64_t ms = gio_ms();
    if (!ms) {
        return "Chua co gio";
    }
    static const char *const THU[] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
    time_t s = ms / 1000 + 7 * 3600;
    tm t;
    gmtime_r(&s, &t);
    char d[24];
    snprintf(d, sizeof(d), "%02d:%02d %s %02d/%02d", t.tm_hour, t.tm_min, THU[t.tm_wday], t.tm_mday, t.tm_mon + 1);
    return d;
}

// Màn hình nền của LCD; dòng 2 thay phiên với các lỗi nền mỗi 2 giây
static void ve_nen(ThietBi &tb)
{
    if (tb.dang_khoa()) {
        return tai_cho::dat_nen("THIET BI BI KHOA", "Goi quan tri");
    }
    if (!s_dk_mat.empty()) {
        tai_cho::co_nguoi();
        return tai_cho::dat_nen("Dang ky " + s_dk_mat, "Nhin vao camera");
    }
    std::vector<const char *> loi;
    if (s_da_cai_mang && !cua::ket_noi()) {
        loi.push_back("Mat ket noi cua");
    }
    if (!strcmp(tai_cho::pir(), "ket")) {
        loi.push_back("PIR loi");
    }
    if (!tai_cho::van_tay_co()) {
        loi.push_back("Van tay loi");
    }
    if (!s_noi) {
        loi.push_back("Mat mang");
    }
    // Có người: dòng 2 đổi lần lượt giữa "hoac dat van tay" và IP trang nhân viên (http://<IP>/), mỗi dòng 2 giây
    bool co_nguoi = tai_cho::den_bat();
    std::vector<std::string> dong2;
    if (co_nguoi) {
        dong2.push_back("hoac dat van tay");
        std::string ip = mang::dia_chi_ip();
        if (!ip.empty()) {
            dong2.push_back(ip.size() <= 13 ? "IP " + ip : ip);  // LCD 16 ký tự
        }
    } else {
        dong2.push_back(gio_lcd());
    }
    dong2.insert(dong2.end(), loi.begin(), loi.end());
    size_t luot = dong_ho_ms() / 2000 % dong2.size();
    tai_cho::dat_nen(co_nguoi ? "Bam * quet mat" : "San sang", dong2[luot]);
}

// Lệnh mở cửa từ dashboard: bo khóa cửa đang mất thì báo ngay, không ghi là đã mở
static bool cua_mat_cho_lenh(const std::string &noi_dung)
{
    std::unique_ptr<cJSON, decltype(&cJSON_Delete)> o(cJSON_Parse(noi_dung.c_str()), cJSON_Delete);
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(o.get(), "method");
    return cJSON_IsString(m) && !strcmp(m->valuestring, "moCua") && !cua::ket_noi() && !s_tb->dang_khoa();
}

// --- tin từ mạng ---

static const char *ly_do_wifi(int ma)
{
    switch (ma) {
    case WIFI_REASON_NO_AP_FOUND:
        return "không thấy mạng này, bo chỉ bắt được sóng 2,4 GHz";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        return "mạng này bảo mật thấp hơn WPA2";
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
        return "có thể sai mật khẩu Wi-Fi";
    default:
        return "bị ngắt";
    }
}

static void khi_co_gio()
{
    s_hang_doi.co_gio(gio_ms() - dong_ho_ms());
    mang::noi_mqtt();
}

// denTatSau, pirKetSau ThietBi không dùng nên đọc thẳng từ bản cauHinh ThietBi đã kiểm và lưu
static void doc_thoi_gian()
{
    int den = 30, pir = 120;
    s_sai_toi_da = 3;
    std::string s;
    if (kho::doc("ch.cauHinh", s)) {
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> o(cJSON_ParseWithLength(s.data(), s.size()), cJSON_Delete);
        auto lay = [&](const char *ten, int nho_nhat, int lon_nhat, int &ra) {
            const cJSON *x = cJSON_GetObjectItemCaseSensitive(o.get(), ten);
            if (cJSON_IsNumber(x) && x->valueint >= nho_nhat && x->valueint <= lon_nhat) {
                ra = x->valueint;
            }
        };
        lay("denTatSau", 5, 3600, den);
        lay("pirKetSau", 10, 3600, pir);
        lay("soLanSaiToiDa", 1, 10, s_sai_toi_da);
    }
    tai_cho::dat_thoi_gian(den, pir);
}

static void dung_cau_hinh(ThietBi &tb)
{
    camera::dat_nguong(tb.nguong_mat());
    doc_thoi_gian();
    std::unique_ptr<cJSON, decltype(&cJSON_Delete)> o(cJSON_CreateObject(), cJSON_Delete);
    for (const auto &[ma, ten] : tb.nhan_vien()) {
        cJSON_AddStringToObject(o.get(), ma.c_str(), ten.c_str());
    }
    char *s = cJSON_PrintUnformatted(o.get());
    std::lock_guard k(s_khoa_bang);
    s_bang_nv = s ? s : "{}";
    cJSON_free(s);
}

static void tin_mang(ThietBi &tb, BoGui &bo_gui, mang::Tin tin, int so, const std::string &chu_de, const std::string &noi_dung)
{
    switch (tin) {
    case mang::Tin::WIFI:
        ESP_LOGI(TAG, "Đã vào Wi-Fi, địa chỉ %s", mang::dia_chi_ip().c_str());
        tai_cho::hien("Dia chi IP", mang::dia_chi_ip(), 5000);
        if (gio_ms()) {
            khi_co_gio();  // giờ còn giữ được sau khi khởi động lại bằng phần mềm
        }
        break;
    case mang::Tin::MAT_WIFI:
        ESP_LOGW(TAG, "Chưa vào được Wi-Fi: %s (mã %d), thử lại sau 3 giây", ly_do_wifi(so), so);
        break;
    case mang::Tin::CO_GIO:
        ESP_LOGI(TAG, "Đã đồng bộ giờ");
        khi_co_gio();
        break;
    case mang::Tin::NOI:
        ESP_LOGI(TAG, "Đã kết nối ThingsBoard");
        s_noi = true;
        bo_gui.ngat();
        for (const char *cd : {"v1/devices/me/attributes", "v1/devices/me/attributes/response/+", "v1/devices/me/rpc/request/+"}) {
            mang::dang_ky_nhan(cd);
        }
        mang::phat(CHU_DE + "attributes/request/1", "{\"sharedKeys\":\"nhanVien,lichVaoCua,gioLam,cauHinh,matKhau\"}", 1);
        tb.bao_thuoc_tinh();
        tb.bao_trang_thai();
        bao_cua();
        bao_tai_cho();
        s_sinh_trac_da_gui.clear();  // vừa nối lại: gửi lại cho chắc
        break;
    case mang::Tin::MAT_NOI:
        if (s_noi) {
            ESP_LOGW(TAG, "Mất kết nối ThingsBoard, sự kiện được giữ lại để gửi bù");
        }
        s_noi = false;
        bo_gui.ngat();
        break;
    case mang::Tin::TU_CHOI:
        ESP_LOGE(TAG, "ThingsBoard từ chối kết nối (mã %d). Kiểm tra lại access token", so);
        break;
    case mang::Tin::XAC_NHAN:
        bo_gui.xac_nhan(so);
        break;
    case mang::Tin::DU_LIEU: {
        const std::string lenh = CHU_DE + "rpc/request/";
        if (chu_de.compare(0, lenh.size(), lenh) == 0) {
            std::string tra_loi = cua_mat_cho_lenh(noi_dung) ? "{\"ok\":false,\"loi\":\"cua_mat_ket_noi\"}" : tb.xu_ly_lenh(noi_dung);
            mang::phat(CHU_DE + "rpc/response/" + chu_de.substr(lenh.size()), tra_loi, 0);
            ESP_LOGI(TAG, "Lệnh từ dashboard: %s", tra_loi.c_str());
        } else {
            tb.nhan_cau_hinh(noi_dung);
            dung_cau_hinh(tb);
            ESP_LOGI(TAG, "Đã nhận cấu hình, %u nhân viên", (unsigned)tb.nhan_vien().size());
        }
        break;
    }
    }
}

// --- tin từ camera và trang web ---

static void tin_camera(ThietBi &tb, camera::Tin tin, const std::string &ten)
{
    switch (tin) {
    case camera::Tin::DUNG_NGUOI:
        return tb.cham_cong(ten, "khuon_mat");
    case camera::Tin::NGUOI_LA:
        return tb.cham_cong("", "khuon_mat");
    case camera::Tin::KHONG_CO_AI:
        return tb.het_gio_cho("khuon_mat");
    case camera::Tin::DANG_KY_XONG:
        s_dk_mat.clear();
        return tb.ket_thuc_dang_ky(ten.c_str());
    }
}

static const web::Noi NOI_WEB = {
    .mo_cua = [](const std::string &ma, const std::string &mat_khau) {
        std::string kq = hoi([=] { return s_tb->mo_cua_wifi(ma, mat_khau); });
        return kq.empty() ? "{\"ok\":false,\"loi\":\"mat_noi\"}" : kq;
    },
    .trang_thai = [] {
        std::lock_guard k(s_khoa_bang);
        return std::string("\"thingsboard\":") + (s_noi ? "true" : "false") + ",\"nhanVien\":" + s_bang_nv + ",\"suKien\":" + s_bang_sk +
               ",\"cua\":\"" + cua::trang_thai() + "\",\"cuaKetNoi\":" + (cua::ket_noi() ? "true" : "false") + ",\"khoa\":" + (s_khoa_web ? "true" : "false") + ",\"den\":" + (tai_cho::den_bat() ? "true" : "false") +
               ",\"denCheDo\":\"" + tai_cho::che_do_den() + "\",\"pir\":\"" + tai_cho::pir() + "\",\"pirMuc\":" + (tai_cho::pir_muc() ? "true" : "false");
    },
};

extern "C" void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());  // phân vùng "nvs" dành cho phần hiệu chỉnh sóng của Wi-Fi
    kho::mo();
    s_hang_doi.nap();

    static BoThat bo;
    static ThietBi tb(bo, esp_app_get_description()->version);
    static BoGui bo_gui;
    s_tb = &tb;
    s_viec = xQueueCreate(32, sizeof(Viec *));
    usb_vao::khoi_dong([](std::string dong) { nho_lam([dong = std::move(dong)] { lenh_usb(tb, dong); }); });
    tai_cho::khoi_dong([](tai_cho::Tin tin, int so, std::string chu) { nho_lam([=] { tin_tai_cho(tb, tin, so, chu); }); });  // LCD "Dang khoi dong"
    camera::khoi_dong([](camera::Tin tin, std::string ten) { nho_lam([=] { tin_camera(tb, tin, ten); }); });
    dung_cau_hinh(tb);

    std::string ssid, mat_khau, token;
    if (!tb.co_mat_khau_admin()) {
        ESP_LOGW(TAG, "Chưa có mật khẩu quản trị trong thuộc tính matKhau, đang dùng mặc định 123456");
    }
    s_da_cai_mang = kho::doc("wifi.ssid", ssid) && kho::doc("wifi.mk", mat_khau) && kho::doc("token", token);
    if (s_da_cai_mang) {
        mang::khoi_dong(ssid, mat_khau, token, [](mang::Tin tin, int so, std::string chu_de, std::string noi_dung) {
            nho_lam([=] { tin_mang(tb, bo_gui, tin, so, chu_de, noi_dung); });
        });
        web::khoi_dong(NOI_WEB);  // trang mở cửa luôn bật; trang camera tùy CONFIG_CHAM_CONG_TRANG_CAMERA
        cua::khoi_dong([](bool, const char *) { nho_lam(khi_cua_doi); });
    } else {
        ESP_LOGW(TAG, "Chưa cài Wi-Fi hoặc token. Chạy bang_lenh.bat trên máy tính để cài");
    }

    int64_t nhip = dong_ho_ms(), lan_lcd = 0;
    while (true) {
        Viec *p;
        if (xQueueReceive(s_viec, &p, pdMS_TO_TICKS(50))) {
            std::unique_ptr<Viec> viec(p);
            (*viec)();
        }
        tb.chay();
        s_khoa_web = tb.dang_khoa();
        bo_gui.chay();
        if (dong_ho_ms() - nhip >= NHIP_TRANG_THAI_MS) {
            nhip = dong_ho_ms();
            tb.bao_trang_thai();
            bao_cua();
            bao_tai_cho();
        }
        if (s_cho_bao_tai_cho && dong_ho_ms() - s_luc_bao_tai_cho >= BAO_TAI_CHO_CACH_MS) {
            bao_tai_cho();
        }
        if (dong_ho_ms() - lan_lcd >= NHIP_LCD_MS) {
            lan_lcd = dong_ho_ms();
            ve_nen(tb);
            bao_sinh_trac(tb);
        }
    }
}
