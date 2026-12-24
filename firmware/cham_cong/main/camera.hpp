#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

// Camera và nhận diện khuôn mặt. Nhận diện chỉ chạy khi có lượt quét, đang đăng ký hoặc có người xem trang camera.
// Các hàm gọi được từ mọi task. Kết quả trả về qua hàm `bao`, gọi từ task nhận diện.
namespace camera {

enum class Tin {
    DUNG_NGUOI,    // lượt quét: khớp với `ten`
    NGUOI_LA,      // lượt quét: có mặt nhưng không khớp ai
    KHONG_CO_AI,   // lượt quét: hết giờ mà không thấy mặt
    DANG_KY_XONG,  // `ten` là kết quả: thanh_cong, sai hoặc het_gio_cho
};
using HamBao = void (*)(Tin tin, std::string ten);

bool khoi_dong(HamBao bao);  // false khi không thấy camera
bool san_sang();
bool dang_quet();  // đang có lượt quét ở cửa (tối đa 10 giây)
bool dang_dang_ky();  // đang đăng ký khuôn mặt

void quet();
bool dang_ky(const std::string &ten);
void huy_dang_ky();
void xoa(const std::string &ten);
int so_mau(const std::string &ten);  // số mẫu khuôn mặt đã lưu của người đó
void xoay_180();
void dat_nguong(float nguong);

std::string trang_thai_json();  // các trường bên trong một object JSON, không có dấu ngoặc ngoài

void them_nguoi_xem(int so);
// Chép khung hình JPEG mới hơn `lan` vào `ra`. Trả về số byte, 0 khi chưa có hình mới.
size_t lay_hinh(uint32_t &lan, uint8_t *ra, size_t cho_trong);

static constexpr size_t HINH_LON_NHAT = 64 * 1024;

}  // namespace camera
