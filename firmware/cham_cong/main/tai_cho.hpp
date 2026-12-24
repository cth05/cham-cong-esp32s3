#pragma once
#include <string>

// Linh kiện tại cửa trên bo S3: LCD 1602 và bàn phím 4x3 (chung I2C, SDA 41 / SCL 40), nút xanh (GPIO 21),
// còi (GPIO 47), đèn trắng (GPIO 2), PIR (GPIO 14), cảm biến vân tay AS608 (UART1, GPIO 39 / 42).
// Hai task riêng: "tai_cho" (I2C, chân GPIO, mỗi 10 ms) và "van_tay" (UART1, mỗi 250 ms).
// Ở đây không quyết định gì về chấm công: chỉ báo việc về task chính qua `bao`, và hiện, kêu theo lệnh của task chính.
// Các hàm gọi được từ mọi task.
namespace tai_cho {

enum class Tin {
    MAT_KHAU,      // bấm # sau khi nhập số: `chu` là các số đã nhập
    QUET,          // bấm * khi chưa nhập số: bắt đầu quét khuôn mặt
    DONG_CUA,      // bấm # khi chưa nhập số
    XEM_IP,        // giữ # 3 giây
    VAN_TAY,       // vừa đặt ngón tay: `so` là ô khớp, -1 khi không khớp mẫu nào
    DANG_KY_XONG,  // đăng ký vân tay xong: `chu` là thanh_cong, sai hoặc het_gio_cho
    DOI_TRANG_THAI,  // đèn hoặc PIR vừa đổi
};
using HamBao = void (*)(Tin tin, int so, std::string chu);

void khoi_dong(HamBao bao);

// LCD. Thông báo hiện `ms` mili giây rồi trả về màn hình nền. dong2b khác rỗng thì dòng 2 đổi qua lại giữa hai chữ.
void hien(const std::string &dong1, const std::string &dong2, int ms, const std::string &dong2b = "");
void dat_nen(const std::string &dong1, const std::string &dong2);  // màn hình khi không có việc gì

// Còi
void keu(int lan, int ms);
void bao_dong(bool bat);  // kêu liên tục, tự tắt sau 60 giây hoặc khi bấm nút xanh
// Nút xanh: chỉ tắt còi. Nút BOOT trên bo: bật/tắt đèn; bật/tắt tay tự về tự động theo PIR khi hết người.

// Có người: bật đèn. Task chính gọi khi đang đăng ký khuôn mặt để giữ đèn.
void co_nguoi();
void dat_thoi_gian(int den_tat_sau_s, int pir_ket_sau_s);

// Vân tay. Ô đánh số như trong cảm biến (0 .. suc_chua - 1).
bool dang_ky_van_tay(int o, const std::string &ma);  // false: không có cảm biến hoặc đang bận
void xoa_van_tay(int o);
bool van_tay_co();
int suc_chua();  // 0 khi chưa thấy cảm biến
bool o_co_mau(int o);  // ô đó đang có mẫu vân tay (theo bảng đọc từ cảm biến)

bool den_bat();
const char *che_do_den();  // "tu_dong", "bat_tay" hoặc "tat_tay" (nút BOOT)
const char *pir();  // "ok", "ket" hoặc "lam_nong"
bool pir_muc();     // mức OUT của PIR lúc này
void gia_lap_phim(char phim);  // lệnh thử qua cáp USB: như bấm một phím

std::string trang_thai_json();  // các trường bên trong một object JSON, không có dấu ngoặc ngoài

}  // namespace tai_cho
