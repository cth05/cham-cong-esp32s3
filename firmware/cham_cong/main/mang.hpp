#pragma once
#include <string>

// Wi-Fi, đồng bộ giờ và MQTT. Mọi việc xảy ra ở đây được chuyển về task chính qua hàm `bao`,
// vì ThietBi và hàng đợi chỉ được dùng từ task chính.
namespace mang {

enum class Tin { WIFI, MAT_WIFI, CO_GIO, NOI, MAT_NOI, TU_CHOI, XAC_NHAN, DU_LIEU };
using HamBao = void (*)(Tin tin, int so, std::string chu_de, std::string noi_dung);

void khoi_dong(const std::string &ssid, const std::string &mat_khau, const std::string &token, HamBao bao);
void noi_mqtt();  // chỉ gọi khi đã có giờ: kiểm tra chứng chỉ TLS cần giờ đúng

// Trả về mã bản tin, hoặc số âm khi không gửi được.
int phat(const std::string &chu_de, const std::string &noi_dung, int qos);
void dang_ky_nhan(const char *chu_de);
int rssi();
std::string dia_chi_ip();

}  // namespace mang
