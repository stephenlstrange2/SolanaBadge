/*
 * Six badge buttons behind a TCA9534 I2C expander (0x20) — NOT GPIOs.
 *
 * Silkscreen -> expander bit (measured on v1, from factory firmware):
 *   UP=P0  LEFT=P1  RIGHT=P2  DOWN=P3  SELECT=P4  CANCEL=P5
 * Buttons are active-low. P6/P7 are unconnected.
 *
 * A small task polls the input register every 10 ms and debounces
 * (3 stable samples). Press/release events land in a FreeRTOS queue.
 * The TCA9534 INT line (GPIO4) is left unused; polling is plenty for
 * six keys and avoids I2C traffic in an ISR path.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BUTTON_UP = 0,     /* P0 */
    BUTTON_LEFT,       /* P1 */
    BUTTON_RIGHT,      /* P2 */
    BUTTON_DOWN,       /* P3 */
    BUTTON_SELECT,     /* P4 — silkscreen "SELECT" (Lua "a") */
    BUTTON_CANCEL,     /* P5 — silkscreen "CANCEL" (Lua "b") */
    BUTTON_COUNT
} button_id_t;

typedef struct {
    button_id_t id;
    bool pressed;
} button_event_t;

/* Init expander + polling task. Returns false if the chip is absent. */
bool buttons_init(void);

/* Queue of button_event_t; receive with timeout 0 to drain. */
QueueHandle_t buttons_queue(void);

/* Currently held buttons, bit mask (1 << button_id_t). */
uint8_t buttons_pressed_mask(void);

/* Silkscreen label: "UP", "LEFT", ... */
const char *button_label(button_id_t id);

#ifdef __cplusplus
}
#endif