#include "config.h"
#include "app_events.h"
#include "ble_link.h"
#include "scanner.h"
#include "sender.h"
#include "serial_cli.h"
#include "wifi_link.h"

#include "solana_badge/board.h"
#include "solana_badge/battery.h"
#include "solana_badge/buttons.h"
#include "solana_badge/display.hpp"
#include "solana_badge/i2c_bus.h"
#include "solana_badge/rgb.h"

#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "datalogger";

/* ---- Button menu ---------------------------------------------------- */

enum {
    ROW_SCAN = 0,
    ROW_SEND,
    ROW_WIFI,
    ROW_SEND_NOW,
    ROW_COUNT,
};

static const uint32_t k_scan_steps[] = {2000, 3000, 5000, 10000, 15000, 30000, 60000};
static const uint32_t k_send_steps[] = {5000, 10000, 15000, 30000, 60000, 120000, 300000};
static int s_row = ROW_SCAN;

static uint32_t step_up(const uint32_t *steps, size_t n, uint32_t cur)
{
    for (size_t i = 0; i < n; i++) {
        if (steps[i] > cur) return steps[i];
    }
    return steps[n - 1];
}

static uint32_t step_down(const uint32_t *steps, size_t n, uint32_t cur)
{
    for (size_t i = n; i > 0; i--) {
        if (steps[i - 1] < cur) return steps[i - 1];
    }
    return steps[0];
}

static uint16_t sol_green(void) { return tft.color565(20, 241, 149); }

/* ---- Screen --------------------------------------------------------- */
/*
 * Partial-update UI: the static chrome (title, divider, hint) is drawn once,
 * and only the menu rows / status lines whose contents actually changed are
 * repainted. No full-screen clears after boot, so there is no flicker.
 */

static void ui_update(void);

static bool s_ui_inited;
static bool s_last_paused;
static char s_last_row_val[ROW_COUNT][16];
static bool s_last_row_sel[ROW_COUNT];
static char s_last_lines[6][80];
static uint16_t s_last_line_col[6];

static void draw_row(int y, const char *label, const char *value, bool selected)
{
    uint16_t bg = selected ? 0x18E7 : TFT_BLACK;
    tft.fillRect(6, y - 2, 308, 20, TFT_BLACK);
    if (selected) {
        tft.fillRoundRect(6, y - 2, 308, 20, 4, 0x18E7);
    }
    tft.setFont(&fonts::Font2);
    tft.setTextColor(selected ? TFT_WHITE : 0x9CF3, bg);
    tft.drawString(label, 14, y);
    int w = tft.textWidth(value, &fonts::Font2);
    tft.drawString(value, 312 - w, y);
}

static void draw_status_line(int index, int y, const char *text, uint16_t color)
{
    tft.fillRect(0, y - 2, 320, 18, TFT_BLACK);
    tft.setFont(&fonts::Font2);
    tft.setTextColor(color, TFT_BLACK);
    tft.drawString(text, 8, y);
}

static void ui_init(void)
{
    memset(s_last_row_val, 0, sizeof(s_last_row_val));
    memset(s_last_row_sel, 0, sizeof(s_last_row_sel));
    memset(s_last_lines, 0, sizeof(s_last_lines));
    memset(s_last_line_col, 0, sizeof(s_last_line_col));
    s_last_paused = false;
    s_ui_inited = true;

    tft.startWrite();
    tft.fillScreen(TFT_BLACK);
    tft.setFont(&fonts::Font2);
    tft.setTextColor(sol_green(), TFT_BLACK);
    tft.drawString("SOLANA DATALOGGER", 8, 4);
    tft.drawFastHLine(6, 120, 308, 0x39E7);
    tft.setFont(&fonts::Font0);
    tft.setTextColor(0x9CF3, TFT_BLACK);
    tft.drawString("LR row | UD change | SELECT scan/send | CANCEL pause", 8, 232);
    tft.endWrite();
    ui_update();
}

static void ui_update(void)
{
    if (!s_ui_inited) return;

    dl_config_t cfg;
    config_get(&cfg);
    dl_scan_stats_t sc;
    scanner_get_stats(&sc);
    dl_send_stats_t sd;
    sender_get_stats(&sd);
    int bat = battery_read_mv();
    char ip[16] = {0};
    bool have_ip = wifi_link_get_ip(ip, sizeof(ip));

    char v_scan[16], v_send[16], v_wifi[16];
    snprintf(v_scan, sizeof(v_scan), "%lus", (unsigned long)(cfg.scan_ms / 1000));
    snprintf(v_send, sizeof(v_send), "%lus", (unsigned long)(cfg.send_ms / 1000));
    strlcpy(v_wifi, cfg.wifi_enabled ? "ON" : "OFF", sizeof(v_wifi));
    const char *row_vals[ROW_COUNT] = {v_scan, v_send, v_wifi, "SELECT"};
    const char *row_labels[ROW_COUNT] = {"SCAN EVERY", "SEND EVERY", "WIFI", "SEND NOW"};

    char lines[6][80];
    uint16_t line_col[6] = {0x9CF3, 0x9CF3, 0x9CF3, 0x9CF3, TFT_WHITE, 0x9CF3};
    if (!cfg.wifi_enabled) {
        snprintf(lines[0], sizeof(lines[0]), "WiFi  OFF");
    } else if (have_ip) {
        snprintf(lines[0], sizeof(lines[0]), "WiFi  ON  %s", ip);
    } else if (cfg.wifi_ssid[0]) {
        snprintf(lines[0], sizeof(lines[0]), "WiFi  joining \"%s\"", cfg.wifi_ssid);
    } else {
        snprintf(lines[0], sizeof(lines[0]), "WiFi  ON  no credentials");
    }

    if (ble_link_is_subscribed())
        snprintf(lines[1], sizeof(lines[1]), "BLE   NUS subscribed");
    else if (ble_link_is_connected())
        snprintf(lines[1], sizeof(lines[1]), "BLE   connected");
    else if (ble_link_is_ready())
        snprintf(lines[1], sizeof(lines[1]), "BLE   advertising");
    else
        snprintf(lines[1], sizeof(lines[1]), "BLE   starting...");

    snprintf(lines[2], sizeof(lines[2]), "Scan #%lu  AP %lu/%lu  BLE %lu/%lu",
             (unsigned long)sc.seq, (unsigned long)sc.ap_count,
             (unsigned long)sc.ap_total, (unsigned long)sc.ble_count,
             (unsigned long)sc.ble_total);
    snprintf(lines[3], sizeof(lines[3]), "Queue %lu  Sent %lu  Drop %lu",
             (unsigned long)sd.queue_len, (unsigned long)sd.sent_records,
             (unsigned long)sd.dropped_records);

    if (sd.last_http_status || strcmp(sd.last_route, "ble") == 0) {
        snprintf(lines[4], sizeof(lines[4]), "Last  %s / %s (HTTP %d)",
                 sd.last_route, sd.last_result, sd.last_http_status);
    } else {
        snprintf(lines[4], sizeof(lines[4]), "Last  %s / %s", sd.last_route,
                 sd.last_result);
    }

    if (bat > 0)
        snprintf(lines[5], sizeof(lines[5]), "Battery  %d.%02d V   tty %s",
                 bat / 1000, (bat % 1000) / 10, ble_link_is_ready() ? "ok" : "...");
    else
        snprintf(lines[5], sizeof(lines[5]), "Battery  --");

    tft.startWrite();
    if (cfg.paused != s_last_paused) {
        s_last_paused = cfg.paused;
        tft.fillRect(232, 2, 88, 20, TFT_BLACK);
        if (cfg.paused) {
            tft.setFont(&fonts::Font2);
            tft.setTextColor(TFT_YELLOW, TFT_BLACK);
            tft.drawString("PAUSED", 240, 4);
        }
    }

    static const int row_y[ROW_COUNT] = {30, 52, 74, 96};
    for (int i = 0; i < ROW_COUNT; i++) {
        bool sel = (s_row == i);
        if (strcmp(s_last_row_val[i], row_vals[i]) != 0 ||
            s_last_row_sel[i] != sel) {
            draw_row(row_y[i], row_labels[i], row_vals[i], sel);
            strlcpy(s_last_row_val[i], row_vals[i], sizeof(s_last_row_val[i]));
            s_last_row_sel[i] = sel;
        }
    }

    static const int line_y[6] = {126, 144, 162, 180, 198, 216};
    for (int i = 0; i < 6; i++) {
        if (strcmp(s_last_lines[i], lines[i]) != 0 ||
            s_last_line_col[i] != line_col[i]) {
            draw_status_line(i, line_y[i], lines[i], line_col[i]);
            strlcpy(s_last_lines[i], lines[i], sizeof(s_last_lines[i]));
            s_last_line_col[i] = line_col[i];
        }
    }
    tft.endWrite();
}

/* ---- RGB status ----------------------------------------------------- */

static void rgb_status_update(void)
{
    static int last_wifi = -1, last_ble = -1;
    dl_config_t cfg;
    config_get(&cfg);
    int wifi = wifi_link_is_connected() ? 1
               : (cfg.wifi_enabled ? 2 : 0);
    int ble = ble_link_is_subscribed() ? 3
              : (ble_link_is_connected() ? 2
                 : (ble_link_is_ready() ? 1 : 0));
    if (wifi == last_wifi && ble == last_ble) return;
    last_wifi = wifi;
    last_ble = ble;

    if (wifi == 1) rgb_set(0, 20, 241, 149);
    else if (wifi == 2) rgb_set(0, 80, 60, 0);
    else rgb_set(0, 0, 0, 0);

    if (ble == 3) rgb_set(1, 153, 69, 255);
    else if (ble == 2) rgb_set(1, 20, 80, 200);
    else if (ble == 1) rgb_set(1, 0, 50, 80);
    else rgb_set(1, 0, 0, 0);
    rgb_show();
}

/* ---- Button handling ------------------------------------------------ */

static void handle_button(button_event_t ev)
{
    dl_config_t cfg;
    config_get(&cfg);
    bool changed = true;

    switch (ev.id) {
    case BUTTON_LEFT:
        s_row = (s_row + ROW_COUNT - 1) % ROW_COUNT;
        break;
    case BUTTON_RIGHT:
        s_row = (s_row + 1) % ROW_COUNT;
        break;
    case BUTTON_UP:
        if (s_row == ROW_SCAN)
            config_set_scan_ms(step_up(k_scan_steps,
                                       sizeof(k_scan_steps) / sizeof(k_scan_steps[0]),
                                       cfg.scan_ms));
        else if (s_row == ROW_SEND)
            config_set_send_ms(step_up(k_send_steps,
                                       sizeof(k_send_steps) / sizeof(k_send_steps[0]),
                                       cfg.send_ms));
        else if (s_row == ROW_WIFI)
            config_set_wifi_enabled(true);
        else
            changed = false;
        break;
    case BUTTON_DOWN:
        if (s_row == ROW_SCAN)
            config_set_scan_ms(step_down(k_scan_steps,
                                         sizeof(k_scan_steps) / sizeof(k_scan_steps[0]),
                                         cfg.scan_ms));
        else if (s_row == ROW_SEND)
            config_set_send_ms(step_down(k_send_steps,
                                         sizeof(k_send_steps) / sizeof(k_send_steps[0]),
                                         cfg.send_ms));
        else if (s_row == ROW_WIFI)
            config_set_wifi_enabled(false);
        else
            changed = false;
        break;
    case BUTTON_SELECT:
        if (s_row == ROW_SEND_NOW) {
            xEventGroupSetBits(app_events(), APP_EVT_SEND_NOW);
            ESP_LOGI(TAG, "button: send now");
            changed = false;
        } else {
            xEventGroupSetBits(app_events(), APP_EVT_SCAN_NOW);
            ESP_LOGI(TAG, "button: scan now");
            changed = false;
        }
        break;
    case BUTTON_CANCEL:
        config_set_paused(!cfg.paused);
        ESP_LOGI(TAG, "button: %s", !cfg.paused ? "paused" : "resumed");
        break;
    default:
        changed = false;
        break;
    }
    if (changed) ui_update();
}

/* ---- BLE command task ----------------------------------------------- */

static void command_task(void *arg)
{
    (void)arg;
    char line[512];
    char reply[2048];
    char out[2100];
    for (;;) {
        if (!ble_link_pop_line(line, sizeof(line), portMAX_DELAY)) continue;
        ESP_LOGI(TAG, "BLE cmd: %s", line);
        config_apply_command(line, reply, sizeof(reply));
        if (reply[0]) {
            ESP_LOGI(TAG, "BLE reply: %s", reply);
            size_t l = strlen(reply);
            if (l + 1 < sizeof(out)) {
                memcpy(out, reply, l);
                out[l++] = '\n';
                ble_link_send(out, l);
            }
        }
    }
}

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Solana Badge datalogger (ESP-IDF %s)", esp_get_idf_version());

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    config_init();
    app_events_init();

    ESP_ERROR_CHECK(i2c_bus_init());
    if (!buttons_init()) ESP_LOGW(TAG, "TCA9534 button expander not found");
    ESP_ERROR_CHECK(battery_init());
    ESP_ERROR_CHECK(rgb_init());
    rgb_set_max_brightness(5);
    display_init();

    ESP_ERROR_CHECK(wifi_link_init());
    ESP_ERROR_CHECK(ble_link_init());
    sender_init();
    scanner_init();

    xTaskCreate(command_task, "cmd", 8192, NULL, 5, NULL);
    serial_cli_init();
    ui_init();
    rgb_status_update();

    TickType_t last_ui = xTaskGetTickCount();
    for (;;) {
        button_event_t ev;
        while (buttons_queue() &&
               xQueueReceive(buttons_queue(), &ev, 0) == pdTRUE) {
            if (ev.pressed) handle_button(ev);
        }
        TickType_t now = xTaskGetTickCount();
        if (now - last_ui >= pdMS_TO_TICKS(500)) {
            last_ui = now;
            ui_update();
            rgb_status_update();
        }
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}
