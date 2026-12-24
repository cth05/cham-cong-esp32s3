#pragma once
#include <cstddef>
#include <string>

// Lưu các mục nhỏ vào phân vùng NVS "du_lieu". Tên mục tối đa 15 ký tự.
// Không mã hóa: ai đọc được flash thì lấy được token, mật khẩu Wi-Fi và khóa K của từng người.
namespace kho {

void mo();
bool doc(const char *ten, std::string &gia_tri);
bool ghi(const char *ten, const void *du_lieu, size_t n);
void xoa(const char *ten);

}  // namespace kho
