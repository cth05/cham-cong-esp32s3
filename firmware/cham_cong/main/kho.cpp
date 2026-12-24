#include "kho.hpp"
#include "esp_check.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "kho";
static const char *PHAN_VUNG = "du_lieu";
static nvs_handle_t h;

void kho::mo()
{
    // Không tự xóa phân vùng khi lỗi: trong đó có mật khẩu và các sự kiện chưa gửi.
    ESP_ERROR_CHECK(nvs_flash_init_partition(PHAN_VUNG));
    ESP_ERROR_CHECK(nvs_open_from_partition(PHAN_VUNG, "cham_cong", NVS_READWRITE, &h));
}

bool kho::doc(const char *ten, std::string &gia_tri)
{
    size_t n = 0;
    if (nvs_get_blob(h, ten, nullptr, &n) != ESP_OK) {
        return false;
    }
    gia_tri.resize(n);
    return nvs_get_blob(h, ten, gia_tri.data(), &n) == ESP_OK;
}

bool kho::ghi(const char *ten, const void *du_lieu, size_t n)
{
    esp_err_t loi = nvs_set_blob(h, ten, du_lieu, n);
    if (loi == ESP_OK) {
        loi = nvs_commit(h);
    }
    if (loi != ESP_OK) {
        ESP_LOGE(TAG, "Không ghi được mục %s: %s", ten, esp_err_to_name(loi));
    }
    return loi == ESP_OK;
}

void kho::xoa(const char *ten)
{
    if (nvs_erase_key(h, ten) == ESP_OK) {
        nvs_commit(h);
    }
}
