#include "web.hpp"
#include "cJSON.h"
#include "camera.hpp"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include <atomic>
#include <cstring>
#include <memory>

static const char *TAG = "web";
static constexpr int NGUOI_XEM_TOI_DA = 2;

extern const char TRANG[] asm("_binary_trang_html_start");
extern const char TRANG_MO_CUA[] asm("_binary_mo_cua_html_start");

// Trừ s_so_luong, mọi biến dưới đây chỉ được dùng từ task của máy chủ HTTP.
static web::Noi s_noi;
static std::atomic<int> s_so_luong{0};

static int64_t bay_gio()
{
    return esp_timer_get_time() / 1000;
}

static esp_err_t tra_json(httpd_req_t *r, const std::string &json, const char *ma = "200 OK")
{
    httpd_resp_set_status(r, ma);
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, json.data(), json.size());
}

static std::unique_ptr<cJSON, decltype(&cJSON_Delete)> doc_json(httpd_req_t *r)
{
    char s[256];
    int n = 0;
    while (r->content_len < sizeof(s) && n < (int)r->content_len) {
        int d = httpd_req_recv(r, s + n, r->content_len - n);
        if (d <= 0) {
            break;
        }
        n += d;
    }
    return {cJSON_ParseWithLength(s, n), cJSON_Delete};
}

static std::string chuoi(const cJSON *o, const char *ten)
{
    const cJSON *x = cJSON_GetObjectItemCaseSensitive(o, ten);
    return cJSON_IsString(x) ? x->valuestring : "";
}

// --- các địa chỉ ---

static esp_err_t gui_trang(httpd_req_t *r, const char *html)
{
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
    return httpd_resp_send(r, html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t trang_mo_cua(httpd_req_t *r)
{
    return gui_trang(r, TRANG_MO_CUA);
}

// Màn hình camera cho người dùng: chỉ xem, không đăng nhập, không có lệnh sửa hay xóa
static esp_err_t trang_camera(httpd_req_t *r)
{
    return gui_trang(r, TRANG);
}

// Nhân viên mở cửa: không cần đăng nhập, ThietBi tự kiểm tra mật khẩu, lịch và bộ đếm sai.
static esp_err_t mo_cua(httpd_req_t *r)
{
    auto nd = doc_json(r);
    return tra_json(r, s_noi.mo_cua(chuoi(nd.get(), "nguoi"), chuoi(nd.get(), "matKhau")));
}

static esp_err_t trang_thai(httpd_req_t *r)
{
    return tra_json(r, "{" + camera::trang_thai_json() + "," + s_noi.trang_thai() + "}");
}

// Mỗi người xem một task, vì truyền hình kéo dài mãi còn máy chủ HTTP chỉ có một task.
static void xem_task(void *tham_so)
{
    auto *r = (httpd_req_t *)tham_so;
    auto *hinh = (uint8_t *)heap_caps_malloc(camera::HINH_LON_NHAT, MALLOC_CAP_SPIRAM);
    camera::them_nguoi_xem(1);
    httpd_resp_set_type(r, "multipart/x-mixed-replace;boundary=khung");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    uint32_t lan = 0;
    int64_t lan_cuoi = bay_gio();
    while (hinh && bay_gio() - lan_cuoi < 5000) {
        size_t n = camera::lay_hinh(lan, hinh, camera::HINH_LON_NHAT);
        if (!n) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        lan_cuoi = bay_gio();
        char dau[96];
        int d = snprintf(dau, sizeof(dau), "--khung\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)n);
        if (httpd_resp_send_chunk(r, dau, d) != ESP_OK || httpd_resp_send_chunk(r, (const char *)hinh, n) != ESP_OK ||
            httpd_resp_send_chunk(r, "\r\n", 2) != ESP_OK) {
            break;
        }
    }
    camera::them_nguoi_xem(-1);
    free(hinh);
    httpd_req_async_handler_complete(r);
    s_so_luong--;
    vTaskDelete(nullptr);
}

static esp_err_t hinh(httpd_req_t *r)
{
    if (!camera::san_sang() || s_so_luong >= NGUOI_XEM_TOI_DA) {
        return tra_json(r, "{\"loi\":\"dang_ban\"}", "503 Service Unavailable");
    }
    httpd_req_t *rieng;
    if (httpd_req_async_handler_begin(r, &rieng) != ESP_OK) {
        return ESP_FAIL;
    }
    s_so_luong++;
    if (xTaskCreatePinnedToCore(xem_task, "xem", 4096, rieng, 4, nullptr, 0) != pdPASS) {
        s_so_luong--;
        httpd_req_async_handler_complete(rieng);
    }
    return ESP_OK;
}

void web::khoi_dong(const Noi &noi)
{
    s_noi = noi;
    httpd_config_t ch = HTTPD_DEFAULT_CONFIG();
    ch.stack_size = 8192;
    ch.lru_purge_enable = true;
    ch.send_wait_timeout = 5;
    ch.max_uri_handlers = 12;
    httpd_handle_t h;
    if (httpd_start(&h, &ch) != ESP_OK) {
        ESP_LOGE(TAG, "Không mở được trang web trên bo");
        return;
    }
    const httpd_uri_t ds[] = {
        {"/", HTTP_GET, trang_mo_cua, nullptr},
        {"/api/mo_cua", HTTP_POST, mo_cua, nullptr},
#if CONFIG_CHAM_CONG_TRANG_CAMERA
        {"/camera", HTTP_GET, trang_camera, nullptr},
        {"/quan-tri", HTTP_GET, trang_camera, nullptr},  // địa chỉ cũ, giữ để link đã lưu vẫn mở được
        {"/api/tt", HTTP_GET, trang_thai, nullptr},
        {"/hinh", HTTP_GET, hinh, nullptr},
#endif
    };
    for (const auto &u : ds) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(h, &u));
    }
}
