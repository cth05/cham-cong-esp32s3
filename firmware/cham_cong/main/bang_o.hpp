#pragma once
#include <map>
#include <string>

// Bảng ô vân tay (thiet_ke_chuc_nang.md mục 4.4): NV01 -> ô 1, NV07 -> ô 7.
// Mã không theo dạng NV + số thì lấy ô trống nhỏ nhất và lưu vào kho ("vt.<mã>").
// Chỉ task chính dùng. `nv` là danh sách nhân viên của ThietBi, `suc_chua` là số ô của cảm biến.
namespace bang_o {

int o_cua(const std::string &ma, const std::map<std::string, std::string> &nv, int suc_chua, bool cap_moi);  // -1: chưa có ô
std::string ma_cua_o(int o, const std::map<std::string, std::string> &nv, int suc_chua);  // "" khi ô không thuộc ai
void bo(const std::string &ma);

}  // namespace bang_o
