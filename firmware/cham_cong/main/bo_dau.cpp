#include "bo_dau.hpp"
#include <cstdint>

// Mỗi dòng: chữ gốc rồi các chữ có dấu của nó
static const char *const BANG[] = {
    "aàáảãạăằắẳẵặâầấẩẫậ", "AÀÁẢÃẠĂẰẮẲẴẶÂẦẤẨẪẬ", "eèéẻẽẹêềếểễệ", "EÈÉẺẼẸÊỀẾỂỄỆ", "iìíỉĩị", "IÌÍỈĨỊ",
    "oòóỏõọôồốổỗộơờớởỡợ", "OÒÓỎÕỌÔỒỐỔỖỘƠỜỚỞỠỢ", "uùúủũụưừứửữự", "UÙÚỦŨỤƯỪỨỬỮỰ", "yỳýỷỹỵ", "YỲÝỶỸỴ", "dđ", "DĐ",
};

// Đọc một ký tự UTF-8 ở vị trí i, đẩy i qua ký tự đó. Trả về 0xFFFD khi chuỗi sai.
static uint32_t doc_ky_tu(const std::string &s, size_t &i)
{
    uint8_t c = s[i++];
    int them = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0x80 && !them) {
        return 0xFFFD;
    }
    uint32_t ma = them ? c & (0x3F >> them) : c;
    for (; them > 0; them--) {
        if (i >= s.size() || ((uint8_t)s[i] & 0xC0) != 0x80) {
            return 0xFFFD;
        }
        ma = ma << 6 | ((uint8_t)s[i++] & 0x3F);
    }
    return ma;
}

static char chu_goc(uint32_t ma)
{
    for (const char *dong : BANG) {
        std::string d = dong;
        for (size_t i = 1; i < d.size();) {
            if (doc_ky_tu(d, i) == ma) {
                return d[0];
            }
        }
    }
    return '?';
}

std::string bo_dau(const std::string &s)
{
    std::string ra;
    for (size_t i = 0; i < s.size();) {
        uint32_t ma = doc_ky_tu(s, i);
        if (ma < 0x80) {
            ra += (char)ma;
        } else if (ma < 0x300 || ma > 0x36F) {  // 0x300..0x36F: dấu tách rời, bỏ đi
            ra += chu_goc(ma);
        }
    }
    return ra;
}
