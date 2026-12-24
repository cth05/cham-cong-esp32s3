#pragma once
// Cảm biến vân tay AS608 (JM-101B) qua UART1, chép từ thu_bo_phan/main/van_tay.hpp (đã chạy trên bo này).
// Gói tin: EF 01, địa chỉ FFFFFFFF, loại, dài (2), nội dung, tổng (2). Chỉ task vân tay trong tai_cho.cpp được gọi.
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include <cstdint>
#include <cstring>

namespace van_tay {

static const gpio_num_t RX = GPIO_NUM_39;  // nhận từ TX của cảm biến (dây cam)
static const gpio_num_t TX = GPIO_NUM_42;  // gửi vào RX của cảm biến (dây trắng)
static const uart_port_t CONG = UART_NUM_1;
static const int KHONG_TRA_LOI = -1, GOI_LOI = -2;

inline bool co = false, dao_day = false;
inline int toc_do = 0, suc_chua = 0;

// Gửi lệnh, trả về mã xác nhận của cảm biến (0 là thành công) hoặc số âm. `ra` nhận phần sau mã xác nhận.
inline int gui(const uint8_t *nd, int n, uint8_t *ra, int ra_dai, int cho_ms)
{
    uint8_t g[32] = {0xEF, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0, (uint8_t)(n + 2)};
    memcpy(g + 9, nd, n);
    uint16_t tong = 1 + n + 2;
    for (int i = 0; i < n; i++) {
        tong += nd[i];
    }
    g[9 + n] = tong >> 8;
    g[10 + n] = tong & 0xFF;
    uart_flush_input(CONG);
    uart_write_bytes(CONG, g, 11 + n);

    uint8_t v[64];
    int da_co = 0, can = 9;
    int64_t het = esp_timer_get_time() + cho_ms * 1000LL;
    while (da_co < can) {
        int64_t con = het - esp_timer_get_time();
        // Hết giờ vẫn đọc nốt phần đã nằm trong bộ đệm: task này có thể bị camera giữ CPU lâu hơn thời gian chờ
        // trong khi cảm biến đã trả lời xong từ trước
        if (uart_read_bytes(CONG, v + da_co, 1, con > 0 ? pdMS_TO_TICKS(con / 1000) + 1 : 0) != 1) {
            if (con <= 0) {
                return da_co ? GOI_LOI : KHONG_TRA_LOI;
            }
            continue;
        }
        // Bỏ byte rác đứng trước EF 01
        if ((da_co == 0 && v[0] != 0xEF) || (da_co == 1 && v[1] != 0x01)) {
            da_co = 0;
            continue;
        }
        if (++da_co == 9) {
            int dai = v[7] << 8 | v[8];
            if (v[6] != 0x07 || dai < 3 || dai > (int)sizeof(v) - 9) {
                return GOI_LOI;
            }
            can = 9 + dai;
        }
    }
    tong = 0;
    for (int i = 6; i < can - 2; i++) {
        tong += v[i];
    }
    if (tong != (v[can - 2] << 8 | v[can - 1])) {
        return GOI_LOI;
    }
    int nd_dai = can - 12;  // trừ 9 byte đầu, mã xác nhận và 2 byte tổng
    if (ra) {
        memset(ra, 0, ra_dai);
        memcpy(ra, v + 10, nd_dai < ra_dai ? nd_dai : ra_dai);
    }
    return v[9];
}

template <int N>
inline int lenh(const uint8_t (&nd)[N], uint8_t *ra = nullptr, int ra_dai = 0, int cho_ms = 1000)
{
    return gui(nd, N, ra, ra_dai, cho_ms);
}

inline bool con_song(int cho_ms = 300)  // kiểm tra mật khẩu mặc định (0), cũng là cách bắt tay
{
    const uint8_t l[] = {0x13, 0, 0, 0, 0};
    return lenh(l, nullptr, 0, cho_ms) == 0;
}

// Dò tốc độ, và thử cả trường hợp hai dây TX/RX bị đảo (phần cứng cho phép đổi chân bằng phần mềm)
inline bool tim()
{
    if (!uart_is_driver_installed(CONG)) {
        ESP_ERROR_CHECK(uart_driver_install(CONG, 512, 0, 0, nullptr, 0));
    }
    co = false;
    static const int tocs[] = {57600, 115200, 38400, 19200, 9600};
    for (int toc : tocs) {
        for (int dao = 0; dao < 2; dao++) {
            uart_config_t c = {};
            c.baud_rate = toc;
            c.data_bits = UART_DATA_8_BITS;
            c.parity = UART_PARITY_DISABLE;
            c.stop_bits = UART_STOP_BITS_1;
            c.source_clk = UART_SCLK_DEFAULT;
            uart_param_config(CONG, &c);
            gpio_reset_pin(RX);
            gpio_reset_pin(TX);
            uart_set_pin(CONG, dao ? RX : TX, dao ? TX : RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
            if (con_song(150) || con_song(150)) {
                uint8_t ts[16];
                const uint8_t doc_ts[] = {0x0F};
                suc_chua = lenh(doc_ts, ts, sizeof(ts)) == 0 ? ts[4] << 8 | ts[5] : 0;
                if (suc_chua <= 0 || suc_chua > 3000) {
                    suc_chua = 162;
                }
                toc_do = toc;
                dao_day = dao;
                return co = true;
            }
        }
    }
    gpio_reset_pin(RX);
    gpio_reset_pin(TX);
    return false;
}

inline int so_mau()
{
    uint8_t r[2];
    const uint8_t l[] = {0x1D};
    return lenh(l, r, 2) == 0 ? r[0] << 8 | r[1] : -1;
}

// Bảng ô đã có mẫu: trang 0 là ô 0..255, trang 1 là ô 256..511; bit i của byte j là ô trang*256 + j*8 + i
inline bool doc_bang(int trang, uint8_t (&ra)[32])
{
    const uint8_t l[] = {0x1F, (uint8_t)trang};
    return lenh(l, ra, 32) == 0;
}

inline int chup()  // 0: có ngón tay, 2: không có
{
    const uint8_t l[] = {0x01};
    return lenh(l);
}

inline int trich(uint8_t bo_dem)
{
    const uint8_t l[] = {0x02, bo_dem};
    return lenh(l);
}

inline int ghep()  // 0x0A: hai lần không khớp nhau
{
    const uint8_t l[] = {0x05};
    return lenh(l);
}

inline int luu(int o)
{
    const uint8_t l[] = {0x06, 1, (uint8_t)(o >> 8), (uint8_t)o};
    return lenh(l);
}

inline int xoa(int o)
{
    const uint8_t l[] = {0x0C, (uint8_t)(o >> 8), (uint8_t)o, 0, 1};
    return lenh(l);
}

inline int tim_khop(int &o, int &diem)  // 0: khớp, 9: không có trong bộ nhớ
{
    uint8_t r[4] = {};
    const uint8_t l[] = {0x04, 1, 0, 0, (uint8_t)(suc_chua >> 8), (uint8_t)suc_chua};
    int m = lenh(l, r, 4, 2000);
    o = r[0] << 8 | r[1];
    diem = r[2] << 8 | r[3];
    return m;
}

}  // namespace van_tay
