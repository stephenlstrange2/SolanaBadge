#include "solana_badge/se050.h"
#include "solana_badge/i2c_bus.h"
#include "solana_badge/board.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "se050";

void se050_set_enabled(bool enabled)
{
    gpio_set_level(PIN_SE050_EN, enabled ? 1 : 0);
}

bool se050_init(void)
{
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_SE050_EN,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&cfg);
    se050_set_enabled(true);
    vTaskDelay(pdMS_TO_TICKS(10));   /* SE050 wake time */

    esp_err_t err = i2c_master_probe(i2c_bus_handle(), SE050_ADDR, 50);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "SE050 present at 0x%02X (EN=GPIO%d)",
                 SE050_ADDR, PIN_SE050_EN);
        return true;
    }
    ESP_LOGW(TAG, "SE050 not responding at 0x%02X", SE050_ADDR);
    return false;
}