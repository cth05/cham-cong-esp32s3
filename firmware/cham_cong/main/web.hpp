#pragma once
#include <functional>
#include <string>

// Hai trang chạy ngay trên bo, mở trong cùng mạng Wi-Fi:
//   http://<địa chỉ bo>/          nhân viên nhập mã và mật khẩu để mở cửa, có tính giờ công (phuongThuc "wifi")
//   http://<địa chỉ bo>/camera    màn hình cho người dùng: camera, khuôn mặt đang thấy, lượt chấm công gần nhất,
//                                 trạng thái cửa. Chỉ xem, không đăng nhập, không có lệnh nào (đăng ký, xóa làm trên dashboard)
namespace web {

// Những việc phải làm ở task chính. Các hàm này chờ kết quả rồi mới trả về.
struct Noi {
    std::string (*mo_cua)(const std::string &ma, const std::string &mat_khau);  // trả lời JSON của ThietBi::mo_cua_wifi
    std::string (*trang_thai)();                    // các trường JSON thêm vào trạng thái camera
};

void khoi_dong(const Noi &noi);

}  // namespace web
