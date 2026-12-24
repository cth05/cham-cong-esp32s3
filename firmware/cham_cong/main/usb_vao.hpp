#pragma once
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <string>

// Trao đổi từng dòng chữ với máy tính. Bo có hai cổng USB (UART và OTG), cắm cổng nào cũng được.
// Mọi thứ in ra đều qua driver ở đây. Console phụ của ESP-IDF phải tắt (CONFIG_ESP_CONSOLE_SECONDARY_NONE),
// nếu không hai bên cùng ghi vào cổng OTG và thỉnh thoảng mất dòng.
// `nhan` được gọi từ task riêng của mỗi cổng.
namespace usb_vao {

using HamNhan = void (*)(std::string dong);
static constexpr size_t DAI_NHAT = 4096;

inline HamNhan s_nhan;

template <int (*DOC)(char *)>
void doc_task(void *)
{
    std::string dong;
    while (true) {
        char c;
        if (DOC(&c) != 1 || c == '\r') {
            continue;
        }
        if (c != '\n') {
            if (dong.size() < DAI_NHAT) {
                dong += c;
            }
        } else if (!dong.empty()) {
            s_nhan(std::move(dong));
            dong.clear();
        }
    }
}

inline int doc_uart(char *c)
{
    return uart_read_bytes(UART_NUM_0, c, 1, portMAX_DELAY);
}

inline int doc_otg(char *c)
{
    return usb_serial_jtag_read_bytes(c, 1, portMAX_DELAY);
}

inline void ghi(const char *s, size_t n, TickType_t cho)
{
    uart_write_bytes(UART_NUM_0, s, n);
    usb_serial_jtag_write_bytes(s, n, usb_serial_jtag_is_connected() ? cho : 0);
}

inline void gui_dong(std::string dong)
{
    dong += '\n';
    ghi(dong.data(), dong.size(), pdMS_TO_TICKS(500));
}

inline int ghi_log(const char *mau, va_list ds)
{
    char s[256];
    int n = vsnprintf(s, sizeof(s), mau, ds);
    if (n > 0) {
        ghi(s, std::min<size_t>(n, sizeof(s) - 1), 0);  // không để log làm chậm thiết bị khi máy tính không đọc
    }
    return n;
}

inline void khoi_dong(HamNhan nhan)
{
    s_nhan = nhan;
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 1024, 1024, 0, nullptr, 0));
    usb_serial_jtag_driver_config_t ch = {.tx_buffer_size = 2048, .rx_buffer_size = 1024};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&ch));
    esp_log_set_vprintf(ghi_log);
    xTaskCreate(doc_task<doc_uart>, "usb_uart", 4096, nullptr, 5, nullptr);
    xTaskCreate(doc_task<doc_otg>, "usb_otg", 4096, nullptr, 5, nullptr);
}

}  // namespace usb_vao
