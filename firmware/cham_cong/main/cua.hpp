#pragma once
#include <string>

// Nói chuyện với bo khóa cửa ESP32 WROOM (firmware khoa_cua) qua UDP cổng 4210, trong cùng mạng Wi-Fi.
// Bản không bảo mật: lệnh dạng chữ "MO 7", "DONG", "TT" (thiet_ke_chuc_nang.md mục 2.2 và 4.7).
// Địa chỉ bo khóa cửa: lấy từ kho ("cua.dc", cài qua cáp USB); chưa có thì tự dò bằng cách phát "TT" cho cả mạng.
namespace cua {

// Gọi từ task của cửa khi kết nối hoặc trạng thái thật của cửa đổi. trang_thai: "mo", "dong" hoặc "" khi chưa biết.
using HamBao = void (*)(bool ket_noi, const char *trang_thai);

void khoi_dong(HamBao bao);
void mo(int giay);  // bo khóa cửa tự đóng sau từng ấy giây, kể cả khi bo S3 không gửi DONG
void dong();
bool ket_noi();
std::string dia_chi();
const char *trang_thai();
bool dat_dia_chi(const std::string &ip);  // lưu lại; chuỗi rỗng thì quay về tự dò

}  // namespace cua
