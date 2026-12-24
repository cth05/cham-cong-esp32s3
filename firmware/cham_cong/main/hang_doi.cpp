#include "hang_doi.hpp"
#include "kho.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

// `stt` tăng liên tục nên 200 sự kiện gần nhất luôn nằm ở 200 ô khác nhau.
static std::string ten_o(uint32_t stt)
{
    return "sk" + std::to_string(stt % HangDoi::TOI_DA);
}

void HangDoi::ghi(const SuKien &sk)
{
    kho::ghi(ten_o(sk.stt).c_str(), &sk, sizeof(sk));
}

void HangDoi::nap()
{
    for (uint32_t i = 0; i < TOI_DA; i++) {
        std::string s;
        if (kho::doc(ten_o(i).c_str(), s) && s.size() == sizeof(SuKien)) {
            SuKien sk;
            memcpy(&sk, s.data(), sizeof(sk));
            if (sk.ts < TS_HOP_LE) {
                sk.ts = 0;  // không rõ giờ và đã qua một lần mất điện: lấy giờ bật nguồn lần này
            }
            m_ds.push_back(sk);
        }
    }
    std::sort(m_ds.begin(), m_ds.end(), [](const SuKien &a, const SuKien &b) { return a.stt < b.stt; });
}

void HangDoi::them(const SuKien &sk)
{
    if (m_ds.size() >= TOI_DA) {
        xoa_dau();
    }
    m_ds.push_back(sk);
    ghi(sk);
}

void HangDoi::xoa_dau()
{
    kho::xoa(ten_o(m_ds.front().stt).c_str());
    m_ds.pop_front();
}

void HangDoi::co_gio(int64_t gio_luc_bat_nguon)
{
    int64_t truoc = 0;
    for (SuKien &sk : m_ds) {
        if (sk.ts < TS_HOP_LE) {
            sk.ts = std::max(sk.ts + gio_luc_bat_nguon, truoc + 1);
            ghi(sk);
        }
        truoc = sk.ts;
    }
}
