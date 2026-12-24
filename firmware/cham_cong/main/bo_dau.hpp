#pragma once
#include <string>

// Đổi chữ tiếng Việt (UTF-8) sang chữ không dấu cho LCD 1602, ví dụ "Nguyễn Văn Đức" -> "Nguyen Van Duc".
// Dấu tách rời (dạng NFD) bị bỏ, ký tự khác ngoài bảng thành '?'.
std::string bo_dau(const std::string &s);
