#include "cua.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "kho.hpp"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

static const char *TAG = "cua";
static constexpr int CONG = 4210;
static constexpr int64_t NHIP_MS = 3000;      // hỏi "TT" để biết bo khóa cửa còn sống
static constexpr int MAT_SAU = 3;             // mất từng ấy nhịp liền thì coi như mất kết nối
static constexpr int64_t CHO_TRA_LOI_MS = 1000;
static constexpr int64_t DO_LAI_MS = 5000;    // chưa có địa chỉ: phát "TT" cho cả mạng mỗi 5 giây

struct Lenh {
    char chu[12];
};

static QueueHandle_t s_lenh;
static cua::HamBao s_bao;
static std::mutex s_khoa;
static in_addr_t s_ip = 0;          // 0: chưa biết địa chỉ
static bool s_tu_dat = false;       // địa chỉ do người cài qua cáp USB, không tự đổi
static std::atomic<bool> s_ket_noi{false};
static const char *s_trang_thai = "";

static int64_t bay_gio() { return esp_timer_get_time() / 1000; }

static void bao_neu_doi(bool ket_noi, const char *tt)
{
    bool doi = ket_noi != s_ket_noi.load() || strcmp(tt, s_trang_thai);
    if (ket_noi != s_ket_noi.load()) {
        if (ket_noi) {
            char ip[16];
            inet_ntoa_r(*(in_addr *)&s_ip, ip, sizeof(ip));
            ESP_LOGI(TAG, "Đã nối bo khóa cửa ở %s", ip);
        } else {
            ESP_LOGW(TAG, "Mất kết nối bo khóa cửa");
        }
    }
    s_ket_noi = ket_noi;
    s_trang_thai = tt;
    if (doi && s_bao) {
        s_bao(ket_noi, tt);
    }
}

static void gui(int sock, in_addr_t ip, const char *chu)
{
    sockaddr_in toi = {};
    toi.sin_family = AF_INET;
    toi.sin_port = htons(CONG);
    toi.sin_addr.s_addr = ip;
    sendto(sock, chu, strlen(chu), 0, (sockaddr *)&toi, sizeof(toi));
}

static void cua_task(void *)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int bat = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &bat, sizeof(bat));
    timeval cho = {0, 100 * 1000};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &cho, sizeof(cho));

    int64_t lan_hoi = 0, lan_do = 0;
    int mat = 0;
    bool dang_cho_tt = false;
    // Lệnh mở/đóng đang chờ trả lời: gửi lại một lần nếu sau 1 giây chưa thấy
    Lenh dang_gui = {};
    int64_t gui_luc = 0;
    int lan_gui = 0;

    while (true) {
        in_addr_t ip;
        {
            std::lock_guard k(s_khoa);
            ip = s_ip;
        }
        int64_t t = bay_gio();

        Lenh l;
        if (xQueueReceive(s_lenh, &l, 0) == pdTRUE) {
            dang_gui = l;
            lan_gui = 0;
            gui_luc = 0;
        }
        if (dang_gui.chu[0] && t - gui_luc >= CHO_TRA_LOI_MS) {
            if (lan_gui >= 2) {
                ESP_LOGW(TAG, "Bo khóa cửa không trả lời lệnh %s", dang_gui.chu);
                dang_gui.chu[0] = 0;
                mat = MAT_SAU;
                bao_neu_doi(false, "");
            } else if (ip) {
                gui(sock, ip, dang_gui.chu);
                gui_luc = t;
                lan_gui++;
            } else {
                ESP_LOGW(TAG, "Chưa biết địa chỉ bo khóa cửa, bỏ lệnh %s", dang_gui.chu);
                dang_gui.chu[0] = 0;
            }
        }

        if (!ip || (!s_tu_dat && mat >= MAT_SAU)) {
            if (t - lan_do >= DO_LAI_MS) {  // tự dò: bo khóa cửa trả lời "TT" về đúng nơi gửi
                gui(sock, htonl(INADDR_BROADCAST), "TT");
                lan_do = t;
            }
        }
        if (ip && t - lan_hoi >= NHIP_MS) {
            if (dang_cho_tt && ++mat >= MAT_SAU) {
                bao_neu_doi(false, "");
            }
            gui(sock, ip, "TT");
            lan_hoi = t;
            dang_cho_tt = true;
        }

        char g[32];
        sockaddr_in tu = {};
        socklen_t n = sizeof(tu);
        int d = recvfrom(sock, g, sizeof(g) - 1, 0, (sockaddr *)&tu, &n);
        if (d <= 0) {
            continue;
        }
        g[d] = 0;
        const char *tt = !strcmp(g, "DA_MO") || !strcmp(g, "TT mo") ? "mo" : !strcmp(g, "DA_DONG") || !strcmp(g, "TT dong") ? "dong" : nullptr;
        if (!tt) {
            continue;
        }
        {
            std::lock_guard k(s_khoa);
            if (s_ip != tu.sin_addr.s_addr) {
                if (s_tu_dat && s_ip) {
                    continue;  // địa chỉ đã cài tay thì không nhận bo khác
                }
                s_ip = tu.sin_addr.s_addr;
                char s[16];
                inet_ntoa_r(tu.sin_addr, s, sizeof(s));
                kho::ghi("cua.tu_do", s, strlen(s));  // nhớ lại cho lần khởi động sau
                ESP_LOGI(TAG, "Tìm thấy bo khóa cửa ở %s", s);
            }
        }
        if ((!strcmp(g, "DA_MO") && !strncmp(dang_gui.chu, "MO", 2)) || (!strcmp(g, "DA_DONG") && !strcmp(dang_gui.chu, "DONG"))) {
            dang_gui.chu[0] = 0;
        }
        mat = 0;
        dang_cho_tt = false;
        bao_neu_doi(true, tt);
    }
}

void cua::khoi_dong(HamBao bao)
{
    s_bao = bao;
    s_lenh = xQueueCreate(4, sizeof(Lenh));
    std::string ip;
    s_tu_dat = kho::doc("cua.dc", ip) && !ip.empty();
    if (s_tu_dat || kho::doc("cua.tu_do", ip)) {
        s_ip = inet_addr(ip.c_str());
        if (s_ip == IPADDR_NONE) {
            s_ip = 0;
            s_tu_dat = false;
        }
    }
    xTaskCreate(cua_task, "cua", 4096, nullptr, 5, nullptr);
}

static void day(const char *chu)
{
    Lenh l = {};
    snprintf(l.chu, sizeof(l.chu), "%s", chu);
    if (s_lenh && xQueueSend(s_lenh, &l, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGW(TAG, "Hàng lệnh cửa đầy, bỏ lệnh %s", chu);
    }
}

void cua::mo(int giay)
{
    char s[12];
    snprintf(s, sizeof(s), "MO %d", giay < 1 ? 1 : giay > 30 ? 30 : giay);
    day(s);
}

void cua::dong() { day("DONG"); }

bool cua::ket_noi() { return s_ket_noi; }

const char *cua::trang_thai() { return s_trang_thai; }

std::string cua::dia_chi()
{
    std::lock_guard k(s_khoa);
    if (!s_ip) {
        return "";
    }
    char s[16];
    inet_ntoa_r(*(in_addr *)&s_ip, s, sizeof(s));
    return s;
}

bool cua::dat_dia_chi(const std::string &ip)
{
    in_addr_t a = ip.empty() ? 0 : inet_addr(ip.c_str());
    if (a == IPADDR_NONE) {
        return false;
    }
    if (ip.empty()) {
        kho::xoa("cua.dc");
    } else if (!kho::ghi("cua.dc", ip.data(), ip.size())) {
        return false;
    }
    std::lock_guard k(s_khoa);
    s_ip = a;
    s_tu_dat = !ip.empty();
    return true;
}
