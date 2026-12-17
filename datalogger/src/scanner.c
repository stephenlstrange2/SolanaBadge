#include "scanner.h"
#include "app_events.h"
#include "ble_link.h"
#include "config.h"
#include "dl_types.h"
#include "sender.h"
#include "wifi_link.h"
#include "solana_badge/battery.h"

#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi_types.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "scanner";
#define SCAN_BLE_MS 900

static dl_scan_stats_t s_stats;
static portMUX_TYPE s_stats_lock = portMUX_INITIALIZER_UNLOCKED;

void scanner_get_stats(dl_scan_stats_t *out)
{
    portENTER_CRITICAL(&s_stats_lock);
    *out = s_stats;
    portEXIT_CRITICAL(&s_stats_lock);
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static const char *auth_name(uint8_t mode)
{
    switch (mode) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "wep";
    case WIFI_AUTH_WPA_PSK: return "wpa";
    case WIFI_AUTH_WPA2_PSK: return "wpa2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "wpa/wpa2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "wpa2-ent";
    case WIFI_AUTH_WPA3_PSK: return "wpa3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "wpa2/wpa3";
    case WIFI_AUTH_WAPI_PSK: return "wapi";
    default: return "other";
    }
}

static void bytes_to_hex(const uint8_t *in, size_t n, char *out)
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = hex[in[i] >> 4];
        out[2 * i + 1] = hex[in[i] & 0x0f];
    }
    out[2 * n] = '\0';
}

static char *build_scan_json(uint32_t seq, uint32_t ts, uint32_t duration,
                             const dl_config_t *cfg,
                             const dl_ap_t *aps, size_t ap_count,
                             uint16_t ap_total,
                             const dl_ble_t *ble, size_t ble_count,
                             uint32_t ble_total)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) return NULL;
    cJSON_AddStringToObject(root, "type", "scan");
    cJSON_AddStringToObject(root, "device", "solana-badge");
    cJSON_AddNumberToObject(root, "seq", seq);
    cJSON_AddNumberToObject(root, "ts_ms", ts);
    cJSON_AddNumberToObject(root, "duration_ms", duration);
    cJSON_AddNumberToObject(root, "scan_interval_ms", cfg->scan_ms);
    cJSON_AddNumberToObject(root, "battery_mv", battery_read_mv());
    cJSON_AddNumberToObject(root, "ap_total", ap_total);
    cJSON_AddNumberToObject(root, "ap_count", ap_count);
    cJSON_AddNumberToObject(root, "ble_total", ble_total);
    cJSON_AddNumberToObject(root, "ble_count", ble_count);

    cJSON *ap_arr = cJSON_AddArrayToObject(root, "aps");
    for (size_t i = 0; i < ap_count; i++) {
        cJSON *a = cJSON_CreateObject();
        if (!a) break;
        cJSON_AddStringToObject(a, "bssid", aps[i].bssid);
        cJSON_AddStringToObject(a, "ssid", aps[i].ssid);
        cJSON_AddNumberToObject(a, "rssi", aps[i].rssi);
        cJSON_AddNumberToObject(a, "ch", aps[i].channel);
        cJSON_AddStringToObject(a, "auth", auth_name(aps[i].authmode));
        cJSON_AddNumberToObject(a, "auth_id", aps[i].authmode);
        cJSON_AddItemToArray(ap_arr, a);
    }

    cJSON *ble_arr = cJSON_AddArrayToObject(root, "ble");
    for (size_t i = 0; i < ble_count; i++) {
        cJSON *b = cJSON_CreateObject();
        if (!b) break;
        cJSON_AddStringToObject(b, "addr", ble[i].addr);
        cJSON_AddNumberToObject(b, "addr_type", ble[i].addr_type);
        cJSON_AddNumberToObject(b, "rssi", ble[i].rssi);
        cJSON_AddStringToObject(b, "name", ble[i].name);
        char hex[DL_ADV_MAX * 2 + 1];
        bytes_to_hex(ble[i].adv, ble[i].adv_len, hex);
        cJSON_AddStringToObject(b, "adv", hex);
        cJSON_AddItemToArray(ble_arr, b);
    }

    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

static void scanner_task(void *arg)
{
    (void)arg;
    uint32_t seq = 0;
    TickType_t last_scan = 0;
    bool have_scanned = false;

    for (;;) {
        dl_config_t cfg;
        config_get(&cfg);
        TickType_t now = xTaskGetTickCount();
        EventBits_t bits = xEventGroupWaitBits(
            app_events(), APP_EVT_SCAN_NOW | APP_EVT_CONFIG_CHANGED,
            pdFALSE, pdFALSE, pdMS_TO_TICKS(100));
        xEventGroupClearBits(app_events(),
                             bits & (APP_EVT_SCAN_NOW | APP_EVT_CONFIG_CHANGED));

        uint32_t elapsed = have_scanned
                               ? (uint32_t)((now - last_scan) * portTICK_PERIOD_MS)
                               : UINT32_MAX;
        bool manual = (bits & APP_EVT_SCAN_NOW) != 0;
        bool due = manual || (!cfg.paused && elapsed >= cfg.scan_ms);
        if (!due) continue;

        last_scan = xTaskGetTickCount();
        have_scanned = true;

        uint32_t t_start = now_ms();
        uint32_t scan_seq = ++seq;

        dl_ble_t *ble = (dl_ble_t *)calloc(DL_MAX_BLE, sizeof(*ble));
        size_t ble_count = 0;
        uint32_t ble_total = 0;
        if (ble && ble_link_is_ready()) {
            esp_err_t err = ble_link_scan(SCAN_BLE_MS, ble, DL_MAX_BLE,
                                          &ble_count, &ble_total);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "BLE scan: %s", esp_err_to_name(err));
            }
        }

        dl_ap_t *aps = (dl_ap_t *)calloc(DL_MAX_APS, sizeof(*aps));
        size_t ap_count = 0;
        uint16_t ap_total = 0;
        if (aps) {
            esp_err_t err = wifi_link_scan_aps(aps, DL_MAX_APS, &ap_count,
                                               &ap_total, 0);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "WiFi scan: %s", esp_err_to_name(err));
            }
        }

        uint32_t duration = now_ms() - t_start;
        char *line = build_scan_json(scan_seq, t_start, duration, &cfg,
                                     aps, ap_count, ap_total,
                                     ble, ble_count, ble_total);
        free(aps);
        free(ble);

        bool pushed = false;
        if (line) {
            pushed = sender_push_record(line);
            if (!pushed) cJSON_free(line);
        }
        ESP_LOGI(TAG, "scan #%lu: ap=%u/%u ble=%u/%lu dur=%lums %s",
                 (unsigned long)scan_seq, (unsigned)ap_count, ap_total,
                 (unsigned)ble_count, (unsigned long)ble_total,
                 (unsigned long)duration, pushed ? "queued" : "dropped");

        portENTER_CRITICAL(&s_stats_lock);
        s_stats.seq = scan_seq;
        s_stats.ts_ms = t_start;
        s_stats.ap_count = ap_count;
        s_stats.ap_total = ap_total;
        s_stats.ble_count = ble_count;
        s_stats.ble_total = ble_total;
        s_stats.duration_ms = duration;
        s_stats.ok = pushed;
        portEXIT_CRITICAL(&s_stats_lock);
    }
}

void scanner_init(void)
{
    memset(&s_stats, 0, sizeof(s_stats));
    xTaskCreate(scanner_task, "scanner", 8192, NULL, 5, NULL);
    ESP_LOGI(TAG, "scanner task started (BLE %d ms + WiFi active scan)",
             SCAN_BLE_MS);
}
