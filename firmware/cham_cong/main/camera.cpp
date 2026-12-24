#include "camera.hpp"
#include "esp_camera.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "face_db.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "human_face_detect.hpp"
#include "human_face_recognition.hpp"
#include "img_converters.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>

static const char *TAG = "camera";
static constexpr int RONG = 320, CAO = 240;
static constexpr size_t CO_KHUNG = RONG * CAO * 2;
static constexpr int MAT_NHO_NHAT = 50;
static constexpr int SO_MAU = 5;
static constexpr int GIAN_MAU_MS = 900;
static constexpr int CHO_DANG_KY_MS = 30000;
static constexpr float CUNG_NGUOI = 0.35f;
static constexpr int CHO_QUET_MS = 10000;
static constexpr int SO_LAN_KHOP = 2;  // số khung liên tiếp cùng một người thì mới tính là nhận ra
static constexpr int SO_LAN_LA = 5;    // số khung có mặt mà không khớp thì kết luận là người lạ

struct Lenh {
    enum Loai { QUET, DANG_KY, HUY, XOA, XOAY } loai;
    char ten[FaceDb::NAME_LEN];
};

static camera::HamBao s_bao;
static bool s_san_sang = false;
static QueueHandle_t s_lenh;
static SemaphoreHandle_t s_can_khung, s_co_khung;
static uint8_t *s_khung;
static std::atomic<int> s_nguoi_xem{0};
static std::atomic<float> s_nguong{FaceDb::THRESHOLD};
static FaceDb s_db;  // chỉ task nhận diện được dùng

static std::mutex s_khoa_hinh;
static uint8_t *s_jpg;
static size_t s_jpg_dai = 0;
static uint32_t s_jpg_lan = 0;

// Những gì trang xem camera hiển thị
static std::mutex s_khoa_tt;
static std::string s_tt_mat = "{\"tt\":\"tat\"}", s_tt_dk = "null", s_tt_nguoi = "[]";
static std::map<std::string, int> s_so_mau;
static std::atomic<bool> s_dang_quet{false}, s_dang_dk{false};

static int bay_gio()
{
    return (int)(esp_timer_get_time() / 1000);
}

static void dat_tt(std::string &muc, const char *mau, ...) __attribute__((format(printf, 2, 3)));
static void dat_tt(std::string &muc, const char *mau, ...)
{
    char s[256];
    va_list ds;
    va_start(ds, mau);
    vsnprintf(s, sizeof(s), mau, ds);
    va_end(ds);
    std::lock_guard k(s_khoa_tt);
    muc = s;
}

static void cap_nhat_nguoi()
{
    std::string ra = "[";
    std::map<std::string, int> dem;
    for (int i = 0; i < s_db.count();) {
        const char *ten = s_db.name_at(i);
        int n = 0;
        while (i < s_db.count() && strcmp(s_db.name_at(i), ten) == 0) {
            i++;
            n++;
        }
        ra += (ra.size() > 1 ? ",{\"ten\":\"" : "{\"ten\":\"") + std::string(ten) + "\",\"n\":" + std::to_string(n) + "}";
        dem[ten] += n;
    }
    std::lock_guard k(s_khoa_tt);
    s_tt_nguoi = ra + "]";
    s_so_mau = std::move(dem);
}

static esp_err_t bat_camera()
{
    camera_config_t c = {};
    c.pin_pwdn = -1;
    c.pin_reset = -1;
    c.pin_xclk = 15;
    c.pin_sccb_sda = 4;
    c.pin_sccb_scl = 5;
    c.pin_d0 = 11;
    c.pin_d1 = 9;
    c.pin_d2 = 8;
    c.pin_d3 = 10;
    c.pin_d4 = 12;
    c.pin_d5 = 18;
    c.pin_d6 = 17;
    c.pin_d7 = 16;
    c.pin_vsync = 6;
    c.pin_href = 7;
    c.pin_pclk = 13;
    c.xclk_freq_hz = 20000000;
    c.ledc_timer = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_RGB565;
    c.frame_size = FRAMESIZE_QVGA;
    c.fb_count = 2;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = CAMERA_GRAB_LATEST;
    esp_err_t loi = esp_camera_init(&c);
    if (loi == ESP_OK) {
        sensor_t *s = esp_camera_sensor_get();
        s->set_vflip(s, 1);  // OV3660 bật lên thì hình bị ngược
        s->set_brightness(s, 1);
    }
    return loi;
}

// Chỉ task này đọc camera: nếu hai task cùng đọc thì task ưu tiên cao hơn lấy hết hình.
static void hinh_task(void *)
{
    while (true) {
        bool can = uxSemaphoreGetCount(s_can_khung) > 0;
        if (!can && s_nguoi_xem == 0) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        camera_fb_t *fb = esp_camera_fb_get();
        if (!fb) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (xSemaphoreTake(s_can_khung, 0)) {
            memcpy(s_khung, fb->buf, std::min(fb->len, CO_KHUNG));
            xSemaphoreGive(s_co_khung);
        }
        uint8_t *jpg = nullptr;
        size_t dai = 0;
        bool ok = s_nguoi_xem > 0 && frame2jpg(fb, 70, &jpg, &dai);
        esp_camera_fb_return(fb);
        if (ok && dai <= camera::HINH_LON_NHAT) {
            std::lock_guard k(s_khoa_hinh);
            memcpy(s_jpg, jpg, dai);
            s_jpg_dai = dai;
            s_jpg_lan++;
        }
        free(jpg);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

class DangKy {
public:
    bool dang_chay() const { return m_chay; }
    bool den_luot() const { return bay_gio() >= m_ke_tiep; }
    bool het_gio() const { return bay_gio() >= m_han; }

    void bat_dau(const char *ten)
    {
        if (!m_mau) {
            m_mau = (float(*)[FaceDb::FEAT_LEN])heap_caps_malloc(sizeof(float[SO_MAU][FaceDb::FEAT_LEN]), MALLOC_CAP_SPIRAM);
        }
        strlcpy(m_ten, ten, sizeof(m_ten));
        m_so = 0;
        m_khac_tu = 0;
        m_han = bay_gio() + CHO_DANG_KY_MS;
        m_ke_tiep = bay_gio() + GIAN_MAU_MS;
        m_chay = true;
        s_dang_dk = true;
        hien("dang_lay");
    }

    void dung(const char *tt, const char *ket_qua, const char *khac = "")
    {
        m_chay = false;
        s_dang_dk = false;
        hien(tt, khac);
        s_bao(camera::Tin::DANG_KY_XONG, ket_qua);
    }

    void them(const float *dt)
    {
        if (m_so == 0) {
            // Một khuôn mặt nằm ở hai tên thì không bao giờ phân biệt được.
            FaceDb::Match m = s_db.match(dt);
            if (m.name && m.sim >= s_nguong && strcmp(m.name, m_ten) != 0) {
                return dung("trung", "sai", m.name);
            }
        } else if (FaceDb::similarity(dt, m_mau[0]) < CUNG_NGUOI) {
            // Mẫu đầu có thể bị lấy lúc mặt đang quay hoặc mờ: khác liên tục quá 3 giây thì bỏ, lấy lại từ đầu
            if (!m_khac_tu) {
                m_khac_tu = bay_gio();
            } else if (bay_gio() - m_khac_tu > 3000) {
                ESP_LOGW(TAG, "Đăng ký %s: các khung sau không giống mẫu đầu, lấy lại từ đầu", m_ten);
                m_so = 0;
                m_khac_tu = 0;
                return hien("dang_lay");
            }
            return hien("khac_nguoi");
        }
        m_khac_tu = 0;
        memcpy(m_mau[m_so++], dt, sizeof(m_mau[0]));
        m_ke_tiep = bay_gio() + GIAN_MAU_MS;
        if (m_so < SO_MAU) {
            return hien("dang_lay");
        }
        esp_err_t loi = s_db.replace_person(m_ten, m_mau, m_so);
        cap_nhat_nguoi();
        dung(loi == ESP_OK ? "xong" : loi == ESP_ERR_NO_MEM ? "day" : "loi_luu", loi == ESP_OK ? "thanh_cong" : "sai");
    }

private:
    void hien(const char *tt, const char *khac = "")
    {
        dat_tt(s_tt_dk, "{\"tt\":\"%s\",\"ten\":\"%s\",\"buoc\":%d,\"tong\":%d,\"khac\":\"%s\"}", tt, m_ten, m_so, SO_MAU, khac);
    }

    bool m_chay = false;
    char m_ten[FaceDb::NAME_LEN] = {};
    float (*m_mau)[FaceDb::FEAT_LEN] = nullptr;
    int m_so = 0, m_ke_tiep = 0, m_han = 0, m_khac_tu = 0;
};

class LuotQuet {
public:
    bool dang_chay() const { return m_chay; }

    void bat_dau()
    {
        m_chay = true;
        m_khop = m_la = 0;
        m_han = bay_gio() + CHO_QUET_MS;
        s_dang_quet = true;
    }

    void huy()
    {
        m_chay = false;
        s_dang_quet = false;
    }

    void thay(const char *ten)  // nullptr: có mặt nhưng không khớp ai
    {
        if (!ten) {
            m_khop = 0;
            if (++m_la >= SO_LAN_LA) {
                ket_thuc(camera::Tin::NGUOI_LA, "");
            }
            return;
        }
        m_khop = m_khop && !strcmp(ten, m_ten) ? m_khop + 1 : 1;
        strlcpy(m_ten, ten, sizeof(m_ten));
        if (m_khop >= SO_LAN_KHOP) {
            ket_thuc(camera::Tin::DUNG_NGUOI, m_ten);
        }
    }

    void xem_gio()
    {
        if (m_chay && bay_gio() >= m_han) {
            ket_thuc(m_la || m_khop ? camera::Tin::NGUOI_LA : camera::Tin::KHONG_CO_AI, "");
        }
    }

private:
    void ket_thuc(camera::Tin tin, const char *ten)
    {
        huy();
        s_bao(tin, ten);
    }

    bool m_chay = false;
    char m_ten[FaceDb::NAME_LEN] = {};
    int m_khop = 0, m_la = 0, m_han = 0;
};

static void lam(const Lenh &l, DangKy &dk, LuotQuet &quet)
{
    switch (l.loai) {
    case Lenh::QUET:
        if (!dk.dang_chay()) {
            quet.bat_dau();
        }
        break;
    case Lenh::DANG_KY:
        quet.huy();
        dk.bat_dau(l.ten);
        break;
    case Lenh::HUY:
        if (dk.dang_chay()) {
            dk.dung("huy", "sai");
        }
        break;
    case Lenh::XOA:
        s_db.remove_person(l.ten);
        cap_nhat_nguoi();
        break;
    case Lenh::XOAY: {
        sensor_t *s = esp_camera_sensor_get();
        s->set_vflip(s, !s->status.vflip);
        s->set_hmirror(s, !s->status.hmirror);
        break;
    }
    }
}

static void nhan_dien_task(void *)
{
    // Nạp mô hình ngay, để lượt quét đầu tiên không phải chờ
    HumanFaceDetect tim_mat(static_cast<HumanFaceDetect::model_type_t>(CONFIG_DEFAULT_HUMAN_FACE_DETECT_MODEL), false);
    HumanFaceFeat mo_hinh(static_cast<HumanFaceFeat::model_type_t>(CONFIG_DEFAULT_HUMAN_FACE_FEAT_MODEL), false);
    DangKy dk;
    LuotQuet quet;
    while (true) {
        Lenh l;
        bool ranh = !dk.dang_chay() && !quet.dang_chay() && s_nguoi_xem == 0;
        if (ranh) {
            dat_tt(s_tt_mat, "{\"tt\":\"tat\"}");
        }
        while (xQueueReceive(s_lenh, &l, ranh ? pdMS_TO_TICKS(200) : 0)) {
            lam(l, dk, quet);
            ranh = false;
        }
        if (dk.dang_chay() && dk.het_gio()) {
            dk.dung("het_gio", "het_gio_cho");
        }
        quet.xem_gio();
        if (!dk.dang_chay() && !quet.dang_chay() && s_nguoi_xem == 0) {
            continue;
        }

        xSemaphoreTake(s_co_khung, 0);  // bỏ khung cũ còn sót từ lần chờ bị quá giờ
        xSemaphoreGive(s_can_khung);
        if (!xSemaphoreTake(s_co_khung, pdMS_TO_TICKS(3000))) {
            dat_tt(s_tt_mat, "{\"tt\":\"loi\"}");
            continue;
        }
        int64_t t0 = esp_timer_get_time();
        dl::image::img_t anh = {.data = s_khung, .width = RONG, .height = CAO, .pix_type = dl::image::DL_IMAGE_PIX_TYPE_RGB565BE};
        auto &ds = tim_mat.run(anh);
        if (ds.size() != 1) {
            dat_tt(s_tt_mat, "{\"tt\":\"%s\"}", ds.empty() ? "khong" : "nhieu");
        } else {
            const auto &m = ds.front();
            const auto &o = m.box;
            if (o[2] - o[0] < MAT_NHO_NHAT) {
                dat_tt(s_tt_mat, "{\"tt\":\"nho\",\"o\":[%d,%d,%d,%d]}", o[0], o[1], o[2], o[3]);
            } else if (dk.dang_chay()) {
                dat_tt(s_tt_mat, "{\"tt\":\"dang_ky\",\"o\":[%d,%d,%d,%d]}", o[0], o[1], o[2], o[3]);
                if (dk.den_luot()) {
                    dk.them((const float *)mo_hinh.run(anh, m.keypoint)->data);
                }
            } else {
                FaceDb::Match k = s_db.match((const float *)mo_hinh.run(anh, m.keypoint)->data);
                bool quen = k.name && k.sim >= s_nguong && k.sim - k.second_sim >= FaceDb::MARGIN;
                dat_tt(s_tt_mat, "{\"tt\":\"%s\",\"ten\":\"%s\",\"giong\":%.3f,\"ms\":%d,\"o\":[%d,%d,%d,%d]}", quen ? "quen" : "la", quen ? k.name : "", k.sim,
                       (int)((esp_timer_get_time() - t0) / 1000), o[0], o[1], o[2], o[3]);
                if (quet.dang_chay()) {
                    quet.thay(quen ? k.name : nullptr);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static bool gui_lenh(Lenh::Loai loai, const std::string &ten = "")
{
    Lenh l = {};
    l.loai = loai;
    strlcpy(l.ten, ten.c_str(), sizeof(l.ten));
    return s_san_sang && xQueueSend(s_lenh, &l, pdMS_TO_TICKS(100));
}

bool camera::khoi_dong(HamBao bao)
{
    s_bao = bao;
    esp_vfs_fat_mount_config_t gan = {};
    gan.max_files = 3;
    gan.format_if_mount_failed = true;  // bo mới tinh chưa có hệ thống file
    wl_handle_t wl;
    ESP_ERROR_CHECK(esp_vfs_fat_spiflash_mount_rw_wl("/db", "storage", &gan, &wl));
    ESP_ERROR_CHECK(s_db.load("/db/people.bin"));
    cap_nhat_nguoi();
    if (esp_err_t loi = bat_camera(); loi != ESP_OK) {
        ESP_LOGE(TAG, "Không thấy camera (%s), hãy kiểm tra cáp camera", esp_err_to_name(loi));
        return false;
    }
    s_lenh = xQueueCreate(8, sizeof(Lenh));
    s_can_khung = xSemaphoreCreateBinary();
    s_co_khung = xSemaphoreCreateBinary();
    s_khung = (uint8_t *)heap_caps_aligned_alloc(16, CO_KHUNG, MALLOC_CAP_SPIRAM);
    s_jpg = (uint8_t *)heap_caps_malloc(HINH_LON_NHAT, MALLOC_CAP_SPIRAM);
    ESP_ERROR_CHECK(s_khung && s_jpg ? ESP_OK : ESP_ERR_NO_MEM);
    s_san_sang = true;
    xTaskCreatePinnedToCore(hinh_task, "hinh", 8192, nullptr, 4, nullptr, 0);
    xTaskCreatePinnedToCore(nhan_dien_task, "nhan_dien", 16384, nullptr, 5, nullptr, 1);
    return true;
}

bool camera::san_sang() { return s_san_sang; }
bool camera::dang_quet() { return s_dang_quet; }
bool camera::dang_dang_ky() { return s_dang_dk; }
void camera::quet() { gui_lenh(Lenh::QUET); }
bool camera::dang_ky(const std::string &ten) { return gui_lenh(Lenh::DANG_KY, ten); }
void camera::huy_dang_ky() { gui_lenh(Lenh::HUY); }
void camera::xoa(const std::string &ten) { gui_lenh(Lenh::XOA, ten); }
void camera::xoay_180() { gui_lenh(Lenh::XOAY); }
int camera::so_mau(const std::string &ten)
{
    std::lock_guard k(s_khoa_tt);
    auto i = s_so_mau.find(ten);
    return i == s_so_mau.end() ? 0 : i->second;
}
void camera::dat_nguong(float nguong) { s_nguong = nguong; }
void camera::them_nguoi_xem(int so) { s_nguoi_xem += so; }

std::string camera::trang_thai_json()
{
    std::lock_guard k(s_khoa_tt);
    return std::string("\"camera\":") + (s_san_sang ? "true" : "false") + ",\"quet\":" + (s_dang_quet ? "true" : "false") + ",\"mat\":" + s_tt_mat +
           ",\"dangKy\":" + s_tt_dk + ",\"nguoi\":" + s_tt_nguoi;
}

size_t camera::lay_hinh(uint32_t &lan, uint8_t *ra, size_t cho_trong)
{
    std::lock_guard k(s_khoa_hinh);
    if (lan == s_jpg_lan || s_jpg_dai > cho_trong) {
        return 0;
    }
    lan = s_jpg_lan;
    memcpy(ra, s_jpg, s_jpg_dai);
    return s_jpg_dai;
}
