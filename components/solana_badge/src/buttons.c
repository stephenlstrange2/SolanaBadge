#include "solana_badge/buttons.h"
#include "solana_badge/i2c_bus.h"
#include "solana_badge/board.h"
#include "esp_log.h"

static const char *TAG = "buttons";

/* TCA9534 registers */
#define REG_INPUT   0x00
#define REG_OUTPUT  0x01
#define REG_POLARITY 0x02
#define REG_CONFIG  0x03

#define ALL_BUTTONS_MASK 0x3F   /* P0..P5 */
#define POLL_MS          10
#define DEBOUNCE_SAMPLES 3

static i2c_master_dev_handle_t s_dev;
static QueueHandle_t s_queue;
static volatile uint8_t s_pressed;

static const char *s_labels[BUTTON_COUNT] = {
    "UP", "LEFT", "RIGHT", "DOWN", "SELECT", "CANCEL",
};

const char *button_label(button_id_t id)
{
    return (id >= 0 && id < BUTTON_COUNT) ? s_labels[id] : "?";
}

QueueHandle_t buttons_queue(void) { return s_queue; }
uint8_t buttons_pressed_mask(void) { return s_pressed; }

static bool read_input(uint8_t *raw)
{
    return i2c_bus_read_reg(s_dev, REG_INPUT, raw, 1) == ESP_OK;
}

static void buttons_task(void *arg)
{
    uint8_t stable = 0, candidate = 0;
    int same = 0;

    uint8_t raw;
    if (read_input(&raw)) {
        stable = (~raw) & ALL_BUTTONS_MASK;   /* active low */
        s_pressed = stable;
    }

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        if (!read_input(&raw)) continue;
        uint8_t pressed = (~raw) & ALL_BUTTONS_MASK;

        if (pressed == candidate) {
            if (same < DEBOUNCE_SAMPLES) same++;
        } else {
            candidate = pressed;
            same = 0;
        }
        if (same != DEBOUNCE_SAMPLES || candidate == stable) continue;

        uint8_t changed = candidate ^ stable;
        stable = candidate;
        s_pressed = stable;
        for (int i = 0; i < BUTTON_COUNT; i++) {
            if (changed & (1 << i)) {
                button_event_t ev = {
                    .id = (button_id_t)i,
                    .pressed = (stable & (1 << i)) != 0,
                };
                xQueueSend(s_queue, &ev, 0);
                ESP_LOGI(TAG, "%s %s", button_label(ev.id),
                         ev.pressed ? "pressed" : "released");
            }
        }
    }
}

bool buttons_init(void)
{
    if (i2c_bus_add_device(TCA9534_ADDR, &s_dev) != ESP_OK) return false;

    uint8_t cfg;
    if (i2c_bus_read_reg(s_dev, REG_CONFIG, &cfg, 1) != ESP_OK) {
        ESP_LOGW(TAG, "TCA9534 not found at 0x%02X", TCA9534_ADDR);
        return false;
    }

    uint8_t val = 0xFF;                     /* all pins inputs */
    i2c_bus_write_reg(s_dev, REG_CONFIG, &val, 1);
    val = 0x00;                             /* no polarity inversion */
    i2c_bus_write_reg(s_dev, REG_POLARITY, &val, 1);

    s_queue = xQueueCreate(16, sizeof(button_event_t));
    xTaskCreate(buttons_task, "buttons", 3072, NULL, 5, NULL);
    ESP_LOGI(TAG, "TCA9534 ready at 0x%02X", TCA9534_ADDR);
    return true;
}