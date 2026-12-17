#include "sender.h"
#include "app_events.h"
#include "ble_link.h"
#include "config.h"
#include "wifi_link.h"
#include "solana_badge/battery.h"

#include "cJSON.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stdlib.h>
#include <string.h>

static const char *TAG = "sender";
#define QUEUE_MAX 8

static SemaphoreHandle_t s_mux;
static char *s_queue[QUEUE_MAX];
static size_t s_q_count;
static dl_send_stats_t s_stats;
static uint32_t s_batch_seq;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void stats_set_locked(const char *route, const char *result,
                             int http_status)
{
    strlcpy(s_stats.last_route, route, sizeof(s_stats.last_route));
    strlcpy(s_stats.last_result, result, sizeof(s_stats.last_result));
    s_stats.last_http_status = http_status;
    s_stats.queue_len = (uint32_t)s_q_count;
}

bool sender_push_record(char *json_line)
{
    if (!json_line) return false;
    xSemaphoreTake(s_mux, portMAX_DELAY);
    if (s_q_count == QUEUE_MAX) {
        cJSON_free(s_queue[0]);
        memmove(&s_queue[0], &s_queue[1], (QUEUE_MAX - 1) * sizeof(char *));
        s_q_count--;
        s_stats.dropped_records++;
    }
    s_queue[s_q_count++] = json_line;
    s_stats.queue_len = (uint32_t)s_q_count;
    xSemaphoreGive(s_mux);
    return true;
}

void sender_get_stats(dl_send_stats_t *out)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    *out = s_stats;
    xSemaphoreGive(s_mux);
}

static char *build_batch(char **items, size_t count, uint32_t seq)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) return NULL;
    cJSON_AddStringToObject(root, "type", "batch");
    cJSON_AddStringToObject(root, "device", "solana-badge");
    cJSON_AddNumberToObject(root, "seq", seq);
    cJSON_AddNumberToObject(root, "ts_ms", now_ms());
    cJSON_AddNumberToObject(root, "battery_mv", battery_read_mv());
    cJSON_AddNumberToObject(root, "count", count);
    cJSON *arr = cJSON_AddArrayToObject(root, "records");
    for (size_t i = 0; i < count; i++) {
        cJSON *rec = cJSON_Parse(items[i]);
        if (rec) cJSON_AddItemToArray(arr, rec);
    }
    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

static esp_err_t send_over_ble(char **items, size_t count)
{
    if (!ble_link_is_subscribed()) return ESP_ERR_INVALID_STATE;
    for (size_t i = 0; i < count; i++) {
        size_t len = strlen(items[i]);
        esp_err_t err = ble_link_send(items[i], len);
        if (err != ESP_OK) return err;
        static const char nl = '\n';
        err = ble_link_send(&nl, 1);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

/* Put failed items back at the front, dropping oldest if over capacity. */
static void requeue_front(char **items, size_t count)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    char *all[2 * QUEUE_MAX];
    size_t total = count + s_q_count;
    if (total > 2 * QUEUE_MAX) total = 2 * QUEUE_MAX; /* unreachable */
    size_t k = 0;
    for (size_t i = 0; i < count && k < 2 * QUEUE_MAX; i++) all[k++] = items[i];
    for (size_t i = 0; i < s_q_count && k < 2 * QUEUE_MAX; i++)
        all[k++] = s_queue[i];

    size_t drop = k > QUEUE_MAX ? k - QUEUE_MAX : 0;
    for (size_t i = 0; i < drop; i++) {
        cJSON_free(all[i]);
        s_stats.dropped_records++;
    }
    s_q_count = 0;
    for (size_t i = drop; i < k; i++) s_queue[s_q_count++] = all[i];
    s_stats.queue_len = (uint32_t)s_q_count;
    xSemaphoreGive(s_mux);
}

static void free_items(char **items, size_t count)
{
    for (size_t i = 0; i < count; i++) cJSON_free(items[i]);
}

static void sender_task(void *arg)
{
    (void)arg;
    TickType_t last_send = 0;
    bool have_sent = false;

    for (;;) {
        dl_config_t cfg;
        config_get(&cfg);
        EventBits_t bits = xEventGroupWaitBits(
            app_events(), APP_EVT_SEND_NOW | APP_EVT_CONFIG_CHANGED,
            pdFALSE, pdFALSE, pdMS_TO_TICKS(50));
        xEventGroupClearBits(app_events(),
                             bits & (APP_EVT_SEND_NOW | APP_EVT_CONFIG_CHANGED));
        TickType_t now = xTaskGetTickCount();

        uint32_t elapsed = have_sent
                               ? (uint32_t)((now - last_send) * portTICK_PERIOD_MS)
                               : UINT32_MAX;
        bool manual = (bits & APP_EVT_SEND_NOW) != 0;
        bool due = manual || elapsed >= cfg.send_ms;
        if (!due) continue;

        last_send = xTaskGetTickCount();
        have_sent = true;

        char *items[QUEUE_MAX];
        xSemaphoreTake(s_mux, portMAX_DELAY);
        size_t count = s_q_count;
        for (size_t i = 0; i < count; i++) items[i] = s_queue[i];
        s_q_count = 0;
        s_stats.queue_len = 0;
        xSemaphoreGive(s_mux);

        if (count == 0) {
            xSemaphoreTake(s_mux, portMAX_DELAY);
            strlcpy(s_stats.last_result, "empty", sizeof(s_stats.last_result));
            strlcpy(s_stats.last_route, "none", sizeof(s_stats.last_route));
            xSemaphoreGive(s_mux);
            ESP_LOGI(TAG, "send tick: queue empty");
            continue;
        }

        bool wifi_ready = cfg.wifi_enabled && wifi_link_is_connected() &&
                          cfg.target_host[0] != '\0';
        bool ble_ready = ble_link_is_subscribed();
        bool wifi_ok = false;
        bool ble_ok = false;
        int http_status = 0;

        /* Send to every available transport: HTTP upload while connected,
         * and BLE NUS too whenever a client is subscribed. */
        if (wifi_ready) {
            char *body = build_batch(items, count, ++s_batch_seq);
            if (body) {
                esp_err_t err = wifi_link_http_post(body, strlen(body),
                                                    &http_status);
                cJSON_free(body);
                wifi_ok = (err == ESP_OK);
            }
        }
        if (ble_ready) {
            ble_ok = (send_over_ble(items, count) == ESP_OK);
            if (!ble_ok && !wifi_ok) ESP_LOGW(TAG, "BLE send failed");
        }
        if (wifi_ready && !wifi_ok && ble_ok) {
            ESP_LOGW(TAG, "HTTP failed; delivered via BLE only");
        } else if (wifi_ok && ble_ready && !ble_ok) {
            ESP_LOGW(TAG, "BLE send failed; delivered via HTTP only");
        }

        bool sent = wifi_ok || ble_ok;
        const char *route;
        if (wifi_ok && ble_ok) route = "both";
        else if (wifi_ok) route = "wifi";
        else if (ble_ok) route = "ble";
        else if (wifi_ready && ble_ready) route = "both";
        else if (wifi_ready) route = "wifi";
        else if (ble_ready) route = "ble";
        else route = "none";
        const char *result = sent ? "ok"
                                  : ((wifi_ready || ble_ready) ? "failed"
                                                                : "no link");

        if (sent) {
            free_items(items, count);
            xSemaphoreTake(s_mux, portMAX_DELAY);
            s_stats.sent_batches++;
            s_stats.sent_records += (uint32_t)count;
            s_stats.last_send_ok_ms = now_ms();
            stats_set_locked(route, result, http_status);
            xSemaphoreGive(s_mux);
            ESP_LOGI(TAG, "sent %u record(s) via %s (HTTP %d)",
                     (unsigned)count, route, http_status);
        } else {
            requeue_front(items, count);
            xSemaphoreTake(s_mux, portMAX_DELAY);
            stats_set_locked(route, result, http_status);
            xSemaphoreGive(s_mux);
            if (strcmp(result, "no link") == 0) {
                ESP_LOGI(TAG, "no transport; %u record(s) queued "
                         "(configure Wi-Fi or connect BLE NUS)",
                         (unsigned)count);
            } else {
                ESP_LOGW(TAG, "send failed (%s); kept %u record(s) queued",
                         result, (unsigned)count);
            }
        }
    }
}

void sender_init(void)
{
    s_mux = xSemaphoreCreateMutex();
    memset(&s_stats, 0, sizeof(s_stats));
    strlcpy(s_stats.last_route, "none", sizeof(s_stats.last_route));
    strlcpy(s_stats.last_result, "empty", sizeof(s_stats.last_result));
    xTaskCreate(sender_task, "sender", 8192, NULL, 4, NULL);
    ESP_LOGI(TAG, "sender task started (queue=%d)", QUEUE_MAX);
}
