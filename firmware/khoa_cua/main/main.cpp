// Bo khóa cửa ESP32 WROOM: chỉ quay servo, nhận lệnh từ bo ESP32-S3 qua LAN (thiet_ke_chuc_nang.md mục 2).
// Bản không bảo mật: lệnh UDP dạng chữ, ai trong mạng gửi cũng được.
//
// UDP cổng 4210 (một gói một lệnh):
//   MO        mở, tự đóng sau 5 giây          -> DA_MO, rồi DA_DONG khi đóng
//   MO 8      mở, tự đóng sau 8 giây (1..30)   -> DA_MO, rồi DA_DONG
//   DONG      đóng ngay                        -> DA_DONG
//   TT        hỏi trạng thái                   -> TT mo | TT dong
// Cáp USB (115200), mỗi dòng một lệnh, bo trả "KQ {...}":
//   tt                                       trạng thái, có địa chỉ IP
//   {"wifi":{"ssid":"Ten","matKhau":"..."}}  cài Wi-Fi (lưu lại, nối ngay)
//   goc_mo N | goc_dong N                    góc mở, góc đóng (0..180), lưu lại
//   chan N                                   chân tín hiệu servo, lưu lại
//   thu_mo | dong                            mở thử, đóng
// Tên trong mạng: cua.local (mDNS).
#include "cJSON.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/uart.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

static const int CONG_UDP = 4210, MO_MAC_DINH_S = 5;
static const char *const PHIEN_BAN = "0.1.0";
// Chân ra an toàn của WROOM: bỏ 6-11 (flash), 34-39 (chỉ vào), 0/2/5/12/15 (chọn chế độ khởi động), 1/3 (USB)
static const int CHAN_DUNG[] = {4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};

// Chân và dải xung đọc chung chỗ với firmware thu_servo_wroom, nên chỉnh ở trang thử servo vẫn giữ
static int32_t chan = 14, xung_min = 500, xung_max = 2400, goc_mo = 30, goc_dong = 0;
static SemaphoreHandle_t khoa;          // giữ cho trạng thái cửa không bị hai task đổi cùng lúc
static bool cua_mo = false;
static int64_t dong_luc = 0;            // ms
static sockaddr_in nguoi_gui = {};      // nơi gửi lệnh MO gần nhất, để báo DA_DONG khi tự đóng
static bool co_nguoi_gui = false;
static int sock = -1;

static char ip[16] = "";
static bool da_cai_wifi = false, co_ip = false, mdns_xong = false;
static int loi_wifi = 0;

static int64_t bay_gio() { return esp_timer_get_time() / 1000; }

__attribute__((format(printf, 1, 2))) static void usb(const char *mau, ...)
{
    char s[256];
    va_list ds;
    va_start(ds, mau);
    int n = vsnprintf(s, sizeof(s) - 2, mau, ds);
    va_end(ds);
    n = n < (int)sizeof(s) - 2 ? n : (int)sizeof(s) - 2;
    s[n++] = '\n';
    uart_write_bytes(UART_NUM_0, s, n);
}

// ======== NVS ========
static void doc_so(const char *vung, const char *ten, int32_t &ra)
{
    nvs_handle_t h;
    if (nvs_open(vung, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, ten, &ra);
        nvs_close(h);
    }
}

static void ghi_so(const char *vung, const char *ten, int32_t v)
{
    nvs_handle_t h;
    if (nvs_open(vung, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, ten, v);
        nvs_commit(h);
        nvs_close(h);
    }
}

static bool chan_hop_le(int n)
{
    for (int c : CHAN_DUNG) {
        if (c == n) {
            return true;
        }
    }
    return false;
}

// ======== Servo ========
static void quay(int goc)
{
    uint32_t us = xung_min + goc * (xung_max - xung_min) / 180;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, us * 16384 / 20000);  // 14 bit, chu kỳ 20 ms
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void gan_chan()
{
    ledc_channel_config_t c = {};
    c.gpio_num = chan;
    c.speed_mode = LEDC_LOW_SPEED_MODE;
    c.channel = LEDC_CHANNEL_0;
    c.timer_sel = LEDC_TIMER_0;
    c.duty = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&c));
}

static void servo_mo_dau()
{
    ledc_timer_config_t t = {};
    t.speed_mode = LEDC_LOW_SPEED_MODE;
    t.duty_resolution = LEDC_TIMER_14_BIT;
    t.timer_num = LEDC_TIMER_0;
    t.freq_hz = 50;
    t.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    gan_chan();
    quay(goc_dong);  // bật nguồn lên là đưa cửa về đóng
}

// ======== Cửa ========
static void gui_udp(const sockaddr_in &toi, const char *s)
{
    if (sock >= 0) {
        sendto(sock, s, strlen(s), 0, (const sockaddr *)&toi, sizeof(toi));
    }
}

static void mo_cua(int giay)
{
    xSemaphoreTake(khoa, portMAX_DELAY);
    if (!cua_mo) {
        quay(goc_mo);
        usb("Cửa: MỞ %d giây", giay);
    }
    cua_mo = true;
    dong_luc = bay_gio() + giay * 1000LL;  // đang mở mà nhận MO thì đếm lại từ đầu
    xSemaphoreGive(khoa);
}

static bool dong_cua()  // true nếu cửa vừa chuyển từ mở sang đóng
{
    xSemaphoreTake(khoa, portMAX_DELAY);
    bool vua_dong = cua_mo;
    cua_mo = false;
    quay(goc_dong);
    xSemaphoreGive(khoa);
    if (vua_dong) {
        usb("Cửa: ĐÓNG");
    }
    return vua_dong;
}

static void tu_dong_task(void *)
{
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(50));
        xSemaphoreTake(khoa, portMAX_DELAY);
        bool het = cua_mo && bay_gio() >= dong_luc;
        sockaddr_in toi = nguoi_gui;
        bool bao = co_nguoi_gui;
        xSemaphoreGive(khoa);
        if (het && dong_cua() && bao) {
            gui_udp(toi, "DA_DONG");
        }
    }
}

// ======== UDP ========
static void udp_task(void *)
{
    sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in dc = {};
    dc.sin_family = AF_INET;
    dc.sin_port = htons(CONG_UDP);
    dc.sin_addr.s_addr = htonl(INADDR_ANY);
    if (sock < 0 || bind(sock, (sockaddr *)&dc, sizeof(dc)) < 0) {
        usb("LỖI: không mở được cổng UDP %d", CONG_UDP);
        vTaskDelete(nullptr);
    }
    char g[64];
    while (true) {
        sockaddr_in tu = {};
        socklen_t n = sizeof(tu);
        int d = recvfrom(sock, g, sizeof(g) - 1, 0, (sockaddr *)&tu, &n);
        if (d <= 0) {
            continue;
        }
        while (d > 0 && (g[d - 1] == '\n' || g[d - 1] == '\r' || g[d - 1] == ' ')) {
            d--;
        }
        g[d] = 0;
        int giay = MO_MAC_DINH_S;
        char du;
        if (!strcmp(g, "MO") || (sscanf(g, "MO %d %c", &giay, &du) == 1 && giay >= 1 && giay <= 30)) {
            xSemaphoreTake(khoa, portMAX_DELAY);
            nguoi_gui = tu;
            co_nguoi_gui = true;
            xSemaphoreGive(khoa);
            mo_cua(giay);
            gui_udp(tu, "DA_MO");
        } else if (!strcmp(g, "DONG")) {
            dong_cua();
            gui_udp(tu, "DA_DONG");
        } else if (!strcmp(g, "TT")) {
            gui_udp(tu, cua_mo ? "TT mo" : "TT dong");
        } else {
            gui_udp(tu, "LOI lenh la");
        }
    }
}

// ======== Wi-Fi ========
static void su_kien_mang(void *, esp_event_base_t loai, int32_t ma, void *dl)
{
    if (loai == WIFI_EVENT && ma == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (loai == WIFI_EVENT && ma == WIFI_EVENT_STA_DISCONNECTED) {
        co_ip = false;
        ip[0] = 0;
        loi_wifi = ((wifi_event_sta_disconnected_t *)dl)->reason;
        vTaskDelay(pdMS_TO_TICKS(2000));  // chạy trong task sự kiện, chờ một chút rồi thử lại
        esp_wifi_connect();
    } else if (loai == IP_EVENT && ma == IP_EVENT_STA_GOT_IP) {
        snprintf(ip, sizeof(ip), IPSTR, IP2STR(&((ip_event_got_ip_t *)dl)->ip_info.ip));
        co_ip = true;
        loi_wifi = 0;
        usb("Wi-Fi: đã vào mạng, IP %s, tên cua.local", ip);
        if (!mdns_xong && mdns_init() == ESP_OK) {
            mdns_hostname_set("cua");
            mdns_instance_name_set("Khoa cua cham cong");
            mdns_xong = true;
        }
    }
}

static bool doc_wifi(wifi_config_t &c)
{
    nvs_handle_t h;
    if (nvs_open("cua", NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t a = sizeof(c.sta.ssid), b = sizeof(c.sta.password);
    bool ok = nvs_get_str(h, "ssid", (char *)c.sta.ssid, &a) == ESP_OK && nvs_get_str(h, "mk", (char *)c.sta.password, &b) == ESP_OK;
    nvs_close(h);
    return ok && c.sta.ssid[0];
}

static void wifi_mo_dau()
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *n = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(n, "cua");
    wifi_init_config_t ic = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&ic));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, su_kien_mang, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, su_kien_mang, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));  // tắt tiết kiệm điện để lệnh đến ngay
    wifi_config_t c = {};
    da_cai_wifi = doc_wifi(c);
    if (da_cai_wifi) {
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &c));
        ESP_ERROR_CHECK(esp_wifi_start());
    }
}

static bool cai_wifi(const char *ssid, const char *mk)
{
    size_t a = strlen(ssid), b = strlen(mk);
    if (!a || a > 32 || (b && (b < 8 || b > 63))) {
        return false;
    }
    nvs_handle_t h;
    if (nvs_open("cua", NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "mk", mk);
    nvs_commit(h);
    nvs_close(h);
    wifi_config_t c = {};
    memcpy(c.sta.ssid, ssid, a);
    memcpy(c.sta.password, mk, b);
    if (da_cai_wifi) {
        esp_wifi_disconnect();
        esp_wifi_set_config(WIFI_IF_STA, &c);
        esp_wifi_connect();
    } else {
        da_cai_wifi = true;
        esp_wifi_set_config(WIFI_IF_STA, &c);
        esp_wifi_start();  // sự kiện STA_START sẽ tự nối
    }
    return true;
}

// ======== Lệnh qua cáp USB ========
static void tra_trang_thai()
{
    wifi_ap_record_t ap = {};
    int rssi = co_ip && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
    usb("KQ {\"loai\":\"khoa_cua\",\"phienBan\":\"%s\",\"daCaiWifi\":%s,\"ip\":\"%s\",\"ten\":\"cua.local\",\"rssi\":%d,"
        "\"loiWifi\":%d,\"congUdp\":%d,\"cua\":\"%s\",\"chan\":%d,\"gocMo\":%d,\"gocDong\":%d}",
        PHIEN_BAN, da_cai_wifi ? "true" : "false", ip, rssi, loi_wifi, CONG_UDP, cua_mo ? "mo" : "dong", (int)chan, (int)goc_mo,
        (int)goc_dong);
}

static void xu_ly_dong(const char *l)
{
    int a;
    char du;
    if (l[0] == '{') {
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> o(cJSON_Parse(l), cJSON_Delete);
        const cJSON *w = o ? cJSON_GetObjectItemCaseSensitive(o.get(), "wifi") : nullptr;
        const cJSON *s = w ? cJSON_GetObjectItemCaseSensitive(w, "ssid") : nullptr;
        const cJSON *m = w ? cJSON_GetObjectItemCaseSensitive(w, "matKhau") : nullptr;
        if (!cJSON_IsString(s) || (m && !cJSON_IsString(m))) {
            return usb("KQ {\"ok\":false,\"loi\":\"sai_tham_so\"}");
        }
        bool ok = cai_wifi(s->valuestring, m ? m->valuestring : "");
        return usb(ok ? "KQ {\"ok\":true}" : "KQ {\"ok\":false,\"loi\":\"sai_wifi\"}");
    }
    if (!strcmp(l, "tt")) {
        return tra_trang_thai();
    }
    if (!strcmp(l, "thu_mo")) {
        mo_cua(MO_MAC_DINH_S);
    } else if (!strcmp(l, "dong")) {
        dong_cua();
    } else if (sscanf(l, "goc_mo %d %c", &a, &du) == 1 && a >= 0 && a <= 180) {
        goc_mo = a;
        ghi_so("cua", "goc_mo", a);
        if (cua_mo) {
            quay(goc_mo);
        }
    } else if (sscanf(l, "goc_dong %d %c", &a, &du) == 1 && a >= 0 && a <= 180) {
        goc_dong = a;
        ghi_so("cua", "goc_dong", a);
        if (!cua_mo) {
            quay(goc_dong);
        }
    } else if (sscanf(l, "chan %d %c", &a, &du) == 1 && chan_hop_le(a)) {
        if (a != chan) {
            gpio_reset_pin((gpio_num_t)chan);
            chan = a;
            ghi_so("servo", "chan", a);
            gan_chan();
            quay(cua_mo ? goc_mo : goc_dong);
        }
    } else {
        return usb("KQ {\"ok\":false,\"loi\":\"lenh_la\"}");
    }
    tra_trang_thai();
}

extern "C" void app_main()
{
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 1024, 512, 0, nullptr, 0));
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    int32_t c = chan, a = xung_min, b = xung_max;
    doc_so("servo", "chan", c);
    doc_so("servo", "min", a);
    doc_so("servo", "max", b);
    if (chan_hop_le(c) && a >= 400 && b <= 2600 && b - a >= 500) {
        chan = c;
        xung_min = a;
        xung_max = b;
    }
    doc_so("cua", "goc_mo", goc_mo);
    doc_so("cua", "goc_dong", goc_dong);
    khoa = xSemaphoreCreateMutex();
    servo_mo_dau();
    wifi_mo_dau();
    xTaskCreate(tu_dong_task, "tu_dong", 3072, nullptr, 6, nullptr);
    xTaskCreate(udp_task, "udp", 4096, nullptr, 5, nullptr);
    usb("Khóa cửa %s: servo GPIO %d, đóng %d°, mở %d°. %s", PHIEN_BAN, (int)chan, (int)goc_dong, (int)goc_mo,
        da_cai_wifi ? "Đang vào Wi-Fi..." : "Chưa cài Wi-Fi");

    char dong[200];
    size_t n = 0;
    while (true) {
        char ch;
        if (uart_read_bytes(UART_NUM_0, &ch, 1, portMAX_DELAY) != 1 || ch == '\r') {
            continue;
        }
        if (ch != '\n') {
            if (n < sizeof(dong) - 1) {
                dong[n++] = ch;
            }
            continue;
        }
        dong[n] = 0;
        if (n) {
            xu_ly_dong(dong);
        }
        n = 0;
    }
}
