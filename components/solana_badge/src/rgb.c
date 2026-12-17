#include "solana_badge/rgb.h"
#include "solana_badge/board.h"
#include "led_strip.h"
#include "esp_log.h"

static const char *TAG = "rgb";
static led_strip_handle_t s_strip;
/* ~5% cap by default so the LEDs are not blinding on the badge. */
static uint8_t s_max_scale = 13; /* (5 * 255 + 50) / 100 */

static uint8_t scale(uint8_t v)
{
    return (uint8_t)(((uint16_t)v * s_max_scale + 127) / 255);
}

void rgb_set_max_brightness(uint8_t percent)
{
    if (percent > 100) percent = 100;
    s_max_scale = (uint8_t)(((uint16_t)percent * 255 + 50) / 100);
}

esp_err_t rgb_init(void)
{
    const led_strip_config_t strip_cfg = {
        .strip_gpio_num = PIN_RGB,
        .max_leds = RGB_LED_COUNT,
        .led_model = LED_MODEL_WS2812,
        .flags = { .invert_out = false },
    };
    const led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,   /* 100 ns ticks */
        .flags = { .with_dma = false },
    };
    esp_err_t err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "init failed: %s", esp_err_to_name(err));
        return err;
    }
    rgb_clear();
    ESP_LOGI(TAG, "%d LEDs on GPIO%d (RMT), max brightness %u%%",
             RGB_LED_COUNT, PIN_RGB,
             (unsigned)((s_max_scale * 100 + 127) / 255));
    return ESP_OK;
}

esp_err_t rgb_set(uint8_t index, uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_strip || index >= RGB_LED_COUNT) return ESP_ERR_INVALID_STATE;
    return led_strip_set_pixel(s_strip, index, scale(r), scale(g), scale(b));
}

esp_err_t rgb_set_all(uint8_t r, uint8_t g, uint8_t b)
{
    for (uint8_t i = 0; i < RGB_LED_COUNT; i++) {
        esp_err_t err = rgb_set(i, r, g, b);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

esp_err_t rgb_show(void)
{
    return s_strip ? led_strip_refresh(s_strip) : ESP_ERR_INVALID_STATE;
}

esp_err_t rgb_clear(void)
{
    if (!s_strip) return ESP_ERR_INVALID_STATE;
    esp_err_t err = led_strip_clear(s_strip);
    return err;
}

void rgb_hsv(uint16_t h, uint8_t s, uint8_t v,
             uint8_t *r, uint8_t *g, uint8_t *b)
{
    h %= 360;
    uint8_t region = h / 60;
    uint16_t frac = (h - region * 60) * 255 / 60;
    uint8_t p = (uint16_t)v * (255 - s) / 255;
    uint8_t q = (uint16_t)v * (255 - (uint16_t)s * frac / 255) / 255;
    uint8_t t = (uint16_t)v * (255 - (uint16_t)s * (255 - frac) / 255) / 255;
    switch (region) {
    case 0:  *r = v; *g = t; *b = p; break;
    case 1:  *r = q; *g = v; *b = p; break;
    case 2:  *r = p; *g = v; *b = t; break;
    case 3:  *r = p; *g = q; *b = v; break;
    case 4:  *r = t; *g = p; *b = v; break;
    default: *r = v; *g = p; *b = q; break;
    }
}
