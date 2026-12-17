/*
 * 2x WS2812B-compatible RGB LEDs on GPIO2, driven by the RMT peripheral
 * through Espressif's led_strip component (vendored in components/).
 *
 * Output brightness is capped at 5% by default so the badge LEDs stay
 * discreet. Call rgb_set_max_brightness() to raise it if needed.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t rgb_init(void);

/* Set one pixel (0..RGB_LED_COUNT-1). Call rgb_show() to latch. */
esp_err_t rgb_set(uint8_t index, uint8_t r, uint8_t g, uint8_t b);

/* Set both LEDs at once. */
esp_err_t rgb_set_all(uint8_t r, uint8_t g, uint8_t b);

/* Push the pixel buffer out to the chain. */
esp_err_t rgb_show(void);

/* All off (and latch). */
esp_err_t rgb_clear(void);

/* Maximum output brightness, 0..100%. Defaults to 5%. */
void rgb_set_max_brightness(uint8_t percent);

/* HSV helper: h in [0,360), s/v in [0,255]. */
void rgb_hsv(uint16_t h, uint8_t s, uint8_t v,
             uint8_t *r, uint8_t *g, uint8_t *b);

#ifdef __cplusplus
}
#endif
