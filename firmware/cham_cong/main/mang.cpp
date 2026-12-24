#include "mang.hpp"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include <cstring>

static const char *TAG = "mang";
static constexpr int64_t CHO_NOI_LAI_US = 3 * 1000 * 1000;
static constexpr int DAI_NHAT = 32 * 1024;

static mang::HamBao s_bao;
static std::string s_token;
static esp_netif_t *s_netif;
static esp_timer_handle_t s_hen_noi_lai;
static esp_mqtt_client_handle_t s_mqtt;

static void khi_wifi(void *, esp_event_base_t nhom, int32_t ma, void *du_lieu)
{
    static bool da_bat_gio = false;
    if (nhom == WIFI_EVENT && ma == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (nhom == WIFI_EVENT && ma == WIFI_EVENT_STA_DISCONNECTED) {
        s_bao(mang::Tin::MAT_WIFI, ((wifi_event_sta_disconnected_t *)du_lieu)->reason, "", "");
        esp_timer_stop(s_hen_noi_lai);
        esp_timer_start_once(s_hen_noi_lai, CHO_NOI_LAI_US);
    } else if (nhom == IP_EVENT && ma == IP_EVENT_STA_GOT_IP) {
        s_bao(mang::Tin::WIFI, 0, "", "");
        if (!da_bat_gio) {
            da_bat_gio = true;
            esp_netif_sntp_start();
        }
    }
}

static void khi_mqtt(void *, esp_event_base_t, int32_t ma, void *du_lieu)
{
    static std::string chu_de, noi_dung;  // bản tin dài về thành nhiều đoạn, chỉ đoạn đầu có chủ đề
    auto *e = (esp_mqtt_event_handle_t)du_lieu;
    switch (ma) {
    case MQTT_EVENT_CONNECTED:
        s_bao(mang::Tin::NOI, 0, "", "");
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_bao(mang::Tin::MAT_NOI, 0, "", "");
        break;
    case MQTT_EVENT_PUBLISHED:
        s_bao(mang::Tin::XAC_NHAN, e->msg_id, "", "");
        break;
    case MQTT_EVENT_ERROR:
        if (e->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            s_bao(mang::Tin::TU_CHOI, e->error_handle->connect_return_code, "", "");
        }
        break;
    case MQTT_EVENT_DATA:
        if (e->total_data_len > DAI_NHAT) {
            break;
        }
        if (e->current_data_offset == 0) {
            chu_de.assign(e->topic, e->topic_len);
            noi_dung.clear();
        }
        noi_dung.append(e->data, e->data_len);
        if ((int)noi_dung.size() == e->total_data_len) {
            s_bao(mang::Tin::DU_LIEU, 0, chu_de, noi_dung);
        }
        break;
    default:
        break;
    }
}

void mang::khoi_dong(const std::string &ssid, const std::string &mat_khau, const std::string &token, HamBao bao)
{
    s_bao = bao;
    s_token = token;
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_netif = esp_netif_create_default_wifi_sta();

    esp_sntp_config_t gio = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2, ESP_SNTP_SERVER_LIST("time.google.com", "pool.ntp.org"));
    gio.start = false;
    gio.sync_cb = [](timeval *) { s_bao(Tin::CO_GIO, 0, "", ""); };
    ESP_ERROR_CHECK(esp_netif_sntp_init(&gio));

    esp_timer_create_args_t hen = {};
    hen.callback = [](void *) { esp_wifi_connect(); };
    hen.name = "noi_lai_wifi";
    ESP_ERROR_CHECK(esp_timer_create(&hen, &s_hen_noi_lai));

    wifi_init_config_t khoi_tao = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&khoi_tao));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, khi_wifi, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, khi_wifi, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    // Trường ssid và password không bắt buộc có ký tự kết thúc khi dùng hết 32 và 64 byte.
    wifi_config_t ch = {};
    memcpy(ch.sta.ssid, ssid.data(), std::min(ssid.size(), sizeof(ch.sta.ssid)));
    memcpy(ch.sta.password, mat_khau.data(), std::min(mat_khau.size(), sizeof(ch.sta.password)));
    ch.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    ch.sta.threshold.authmode = mat_khau.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &ch));
    ESP_ERROR_CHECK(esp_wifi_start());
}

void mang::noi_mqtt()
{
    if (s_mqtt) {
        return;
    }
    esp_mqtt_client_config_t ch = {};
    ch.broker.address.uri = "mqtts://mqtt.thingsboard.cloud:8883";
    ch.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    ch.credentials.username = s_token.c_str();
    ch.session.keepalive = 60;
    ch.network.reconnect_timeout_ms = 5000;
    ch.buffer.size = 4096;
    ch.task.stack_size = 8192;
    s_mqtt = esp_mqtt_client_init(&ch);
    if (!s_mqtt) {
        ESP_LOGE(TAG, "Không tạo được kết nối MQTT");
        return;
    }
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(s_mqtt, MQTT_EVENT_ANY, khi_mqtt, nullptr));
    ESP_ERROR_CHECK(esp_mqtt_client_start(s_mqtt));
}

int mang::phat(const std::string &chu_de, const std::string &noi_dung, int qos)
{
    return s_mqtt ? esp_mqtt_client_publish(s_mqtt, chu_de.c_str(), noi_dung.data(), noi_dung.size(), qos, 0) : -1;
}

void mang::dang_ky_nhan(const char *chu_de)
{
    esp_mqtt_client_subscribe_single(s_mqtt, chu_de, 1);
}

int mang::rssi()
{
    int r = 0;
    return s_netif && esp_wifi_sta_get_rssi(&r) == ESP_OK ? r : 0;  // gọi khi Wi-Fi chưa khởi tạo thì bo bị treo và khởi động lại
}

std::string mang::dia_chi_ip()
{
    esp_netif_ip_info_t ip = {};
    char s[16] = "";
    if (s_netif && esp_netif_get_ip_info(s_netif, &ip) == ESP_OK && ip.ip.addr) {
        esp_ip4addr_ntoa(&ip.ip, s, sizeof(s));
    }
    return s;
}
