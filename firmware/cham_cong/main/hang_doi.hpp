#pragma once
#include "thiet_bi.hpp"
#include <deque>

// Các sự kiện chưa được ThingsBoard xác nhận. Nằm cả trong flash nên mất điện không mất dữ liệu.
class HangDoi {
public:
    static constexpr size_t TOI_DA = 200;

    void nap();  // đọc lại các sự kiện còn sót từ lần chạy trước
    void them(const SuKien &sk);
    void xoa_dau();
    void co_gio(int64_t gio_luc_bat_nguon);  // đổi thời điểm "ms từ lúc bật nguồn" thành giờ UTC

    bool rong() const { return m_ds.empty(); }
    size_t so_luong() const { return m_ds.size(); }
    const SuKien &dau() const { return m_ds.front(); }

private:
    static void ghi(const SuKien &sk);
    std::deque<SuKien> m_ds;
};
