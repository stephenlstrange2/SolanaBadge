/*
 * Solana Badge — ESP-IDF boilerplate demo.
 *
 * Brings up every peripheral and shows a live status screen:
 *   - six buttons (TCA9534) with press highlighting
 *   - stereo PDM mic level bars
 *   - VSYS battery voltage + SE050 presence
 *   - RGB LEDs running the Solana gradient
 *
 * Controls: SELECT cycles RGB mode, UP/DOWN change backlight brightness.
 * Replace the UI with your own app; the drivers in drivers/ are the
 * reusable part.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_idf_version.h"

#include "solana_badge/board.h"
#include "solana_badge/i2c_bus.h"
#include "solana_badge/buttons.h"
#include "solana_badge/rgb.h"
#include "solana_badge/mic.h"
#include "solana_badge/battery.h"
#include "solana_badge/se050.h"
#include "solana_badge/display.hpp"

#include <math.h>

static const char *TAG = "badge";

/* Solana brand colors */
static constexpr uint8_t SOL_GREEN[3] = {20, 241, 149};   /* #14F195 */
static constexpr uint8_t SOL_PURPLE[3] = {153, 69, 255};  /* #9945FF */

static bool s_buttons_ok, s_mic_ok, s_se050_ok;
static int s_rgb_mode = 0;          /* 0 gradient, 1 solid, 2 off */
static int s_brightness = 200;

/* ------------------------------------------------------------------ UI */

static void draw_card(int x, int y, int w, int h, const char *title)
{
    tft.drawRoundRect(x, y, w, h, 6, 0x39E7);
    tft.setFont(&fonts::Font0);
    tft.setTextColor(0x9CF3, TFT_BLACK);
    tft.drawString(title, x + 8, y + 5);
}

static void draw_static_ui()
{
    tft.fillScreen(TFT_BLACK);
    tft.setFont(&fonts::Font2);
    tft.setTextColor(tft.color565(SOL_GREEN[0], SOL_GREEN[1], SOL_GREEN[2]),
                     TFT_BLACK);
    tft.drawString("SOLANA BADGE // ESP-IDF", 8, 6);

    draw_card(8, 30, 148, 88, "BUTTONS");
    draw_card(164, 30, 148, 88, "AUDIO");
    draw_card(8, 126, 148, 78, "POWER");
    draw_card(164, 126, 148, 78, "RGB / SYS");

    tft.setFont(&fonts::Font0);
    tft.setTextColor(0x9CF3, TFT_BLACK);
    tft.drawString("SELECT: RGB mode   UP/DOWN: brightness", 8, 228);
}

static void draw_buttons(uint8_t pressed)
{
    tft.setFont(&fonts::Font2);
    for (int i = 0; i < BUTTON_COUNT; i++) {
        int col = i % 3, row = i / 3;
        int x = 16 + col * 46, y = 52 + row * 32;
        bool down = pressed & (1 << i);
        uint16_t bg = down ? tft.color565(SOL_PURPLE[0], SOL_PURPLE[1],
                                          SOL_PURPLE[2])
                           : uint16_t(0x18E7);
        tft.fillRoundRect(x, y, 42, 24, 4, bg);
        tft.setTextColor(down ? TFT_WHITE : 0x9CF3, bg);
        tft.drawCenterString(button_label((button_id_t)i), x + 21, y + 6);
    }
}

static void draw_level_bar(int x, int y, int w, int h, int pct,
                           const char *label)
{
    tft.setFont(&fonts::Font0);
    tft.setTextColor(0x9CF3, TFT_BLACK);
    tft.drawString(label, x, y);
    int bx = x + 12, bw = w - 12;
    tft.drawRect(bx, y, bw, h, 0x39E7);
    int fill = (bw - 2) * pct / 100;
    uint16_t col = tft.color565(SOL_GREEN[0], SOL_GREEN[1], SOL_GREEN[2]);
    if (fill > 0) tft.fillRect(bx + 1, y + 1, fill, h - 2, col);
    if (fill < bw - 2)
        tft.fillRect(bx + 1 + fill, y + 1, bw - 2 - fill, h - 2, TFT_BLACK);
}

static void draw_audio()
{
    int l = 0, r = 0;
    if (s_mic_ok) mic_levels(&l, &r);
    draw_level_bar(172, 56, 132, 12, l, "L");
    draw_level_bar(172, 84, 132, 12, r, "R");
    if (!s_mic_ok) {
        tft.setFont(&fonts::Font0);
        tft.setTextColor(TFT_RED, TFT_BLACK);
        tft.drawString("PDM init failed", 172, 104);
    }
}

static void draw_power()
{
    tft.setFont(&fonts::Font2);
    int mv = battery_read_mv();
    char line[32];
    if (mv > 0) {
        snprintf(line, sizeof(line), "VSYS %d.%02d V", mv / 1000,
                 (mv % 1000) / 10);
    } else {
        snprintf(line, sizeof(line), "VSYS --");
    }
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString(line, 16, 52 + 84);

    tft.setFont(&fonts::Font0);
    tft.setTextColor(s_se050_ok ? TFT_GREEN : TFT_ORANGE, TFT_BLACK);
    tft.drawString(s_se050_ok ? "SE050: ONLINE " : "SE050: ABSENT  ", 16,
                   52 + 106);
    tft.setTextColor(s_buttons_ok ? TFT_GREEN : TFT_ORANGE, TFT_BLACK);
    tft.drawString(s_buttons_ok ? "TCA9534: OK    " : "TCA9534: ABSENT", 16,
                   52 + 118);
}

static void draw_rgb_status()
{
    static const char *modes[] = {"GRADIENT", "SOLID   ", "OFF     "};
    tft.setFont(&fonts::Font2);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString(modes[s_rgb_mode], 172, 148);
    char line[24];
    snprintf(line, sizeof(line), "BL %d", s_brightness);
    tft.drawString(line, 172, 170);
}

/* ----------------------------------------------------------------- RGB */

static void update_rgb(uint32_t t_ms)
{
    if (s_rgb_mode == 2) {
        rgb_clear();
        return;
    }
    if (s_rgb_mode == 1) {
        rgb_set_all(SOL_GREEN[0], SOL_GREEN[1], SOL_GREEN[2]);
        rgb_show();
        return;
    }
    /* Gradient: breathe between Solana green and purple, LEDs offset. */
    for (int i = 0; i < RGB_LED_COUNT; i++) {
        float phase = t_ms / 1200.0f + i * 1.6f;
        float k = (sinf(phase) + 1.0f) * 0.5f;   /* 0..1 */
        uint8_t r = SOL_GREEN[0] + (SOL_PURPLE[0] - SOL_GREEN[0]) * k;
        uint8_t g = SOL_GREEN[1] + (SOL_PURPLE[1] - SOL_GREEN[1]) * k;
        uint8_t b = SOL_GREEN[2] + (SOL_PURPLE[2] - SOL_GREEN[2]) * k;
        rgb_set(i, r, g, b);
    }
    rgb_show();
}

/* ---------------------------------------------------------------- main */

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Solana Badge v1 boilerplate (ESP-IDF %s)",
             esp_get_idf_version());

    ESP_ERROR_CHECK(i2c_bus_init());
    s_buttons_ok = buttons_init();
    s_se050_ok = se050_init();
    ESP_ERROR_CHECK(battery_init());
    ESP_ERROR_CHECK(rgb_init());
    rgb_set_max_brightness(5);
    display_init();
    s_mic_ok = mic_init() == ESP_OK;

    draw_static_ui();
    draw_buttons(0);
    draw_audio();
    draw_power();
    draw_rgb_status();

    uint32_t last_audio = 0, last_power = 0, last_rgb = 0;
    for (;;) {
        uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;

        /* Button events */
        button_event_t ev;
        while (xQueueReceive(buttons_queue(), &ev, 0) == pdTRUE) {
            if (ev.pressed) {
                switch (ev.id) {
                case BUTTON_SELECT:
                    s_rgb_mode = (s_rgb_mode + 1) % 3;
                    draw_rgb_status();
                    break;
                case BUTTON_UP:
                    if (s_brightness < 255) s_brightness += 25;
                    tft.setBrightness(s_brightness);
                    draw_rgb_status();
                    break;
                case BUTTON_DOWN:
                    if (s_brightness > 25) s_brightness -= 25;
                    tft.setBrightness(s_brightness);
                    draw_rgb_status();
                    break;
                default:
                    break;
                }
            }
            draw_buttons(buttons_pressed_mask());
        }

        if (now - last_audio >= 60) {
            last_audio = now;
            draw_audio();
        }
        if (now - last_power >= 1000) {
            last_power = now;
            draw_power();
        }
        if (now - last_rgb >= 40) {
            last_rgb = now;
            update_rgb(now);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}