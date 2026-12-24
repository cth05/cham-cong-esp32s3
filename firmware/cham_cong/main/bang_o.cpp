#include "bang_o.hpp"
#include "kho.hpp"
#include <cstdlib>

// Ô theo số ở cuối mã "NV<số>", hoặc -1
static int o_theo_ma(const std::string &ma)
{
    if (ma.size() < 3 || ma.compare(0, 2, "NV") || ma.find_first_not_of("0123456789", 2) != std::string::npos) {
        return -1;
    }
    return atoi(ma.c_str() + 2);
}

static int o_da_luu(const std::string &ma)
{
    std::string s;
    return kho::doc(("vt." + ma).c_str(), s) ? atoi(s.c_str()) : -1;
}

int bang_o::o_cua(const std::string &ma, const std::map<std::string, std::string> &nv, int suc_chua, bool cap_moi)
{
    int o = o_theo_ma(ma);
    if (o < 0) {
        o = o_da_luu(ma);
    }
    if (o >= 1 && o < suc_chua) {
        return o;
    }
    if (!cap_moi || o_theo_ma(ma) >= 0) {
        return -1;  // NV có số lớn hơn sức chứa của cảm biến
    }
    for (o = 1; o < suc_chua; o++) {
        bool trong = true;
        for (const auto &[khac, ten] : nv) {
            trong = trong && (khac == ma || o_cua(khac, nv, suc_chua, false) != o);
        }
        if (trong) {
            std::string s = std::to_string(o);
            return kho::ghi(("vt." + ma).c_str(), s.data(), s.size()) ? o : -1;
        }
    }
    return -1;
}

std::string bang_o::ma_cua_o(int o, const std::map<std::string, std::string> &nv, int suc_chua)
{
    for (const auto &[ma, ten] : nv) {
        if (o >= 1 && o_cua(ma, nv, suc_chua, false) == o) {
            return ma;
        }
    }
    return "";
}

void bang_o::bo(const std::string &ma)
{
    kho::xoa(("vt." + ma).c_str());
}
