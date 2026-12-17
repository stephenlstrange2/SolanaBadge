#include "wifi_link.h"
#include "config.h"

#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "wifi_link";

static SemaphoreHandle_t s_mux;
static esp_netif_t *s_netif;
static volatile bool s_connected;
static char s_ip[16];

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        s_ip[0] = '\0';
        ESP_LOGI(TAG, "disconnected");
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&e->ip_info.ip));
        s_connected = true;
        ESP_LOGI(TAG, "got ip %s", s_ip);
    }
}

static bool same_radio_config(const dl_config_t *a, const dl_config_t *b)
{
    return a->wifi_enabled == b->wifi_enabled &&
           strcmp(a->wifi_ssid, b->wifi_ssid) == 0 &&
           strcmp(a->wifi_pass, b->wifi_pass) == 0;
}

static void wifi_link_task(void *arg)
{
    (void)arg;
    dl_config_t applied;
    memset(&applied, 0, sizeof(applied));
    bool have_applied = false;
    TickType_t last_attempt = 0;
    bool ever_attempted = false;

    for (;;) {
        dl_config_t cfg;
        config_get(&cfg);
        TickType_t now = xTaskGetTickCount();
        bool changed = !have_applied || !same_radio_config(&applied, &cfg);
        if (changed) {
            applied = cfg;
            have_applied = true;
            xSemaphoreTake(s_mux, portMAX_DELAY);
            if (!cfg.wifi_enabled || cfg.wifi_ssid[0] == '\0') {
                esp_wifi_disconnect();
                s_connected = false;
                s_ip[0] = '\0';
                ever_attempted = false;
            } else {
                wifi_config_t wc;
                memset(&wc, 0, sizeof(wc));
                strlcpy((char *)wc.sta.ssid, cfg.wifi_ssid,
                        sizeof(wc.sta.ssid));
                strlcpy((char *)wc.sta.password, cfg.wifi_pass,
                        sizeof(wc.sta.password));
                wc.sta.threshold.authmode =
                    cfg.wifi_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
                wc.sta.pmf_cfg.capable = true;
                esp_wifi_disconnect();
                esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wc);
                if (err != ESP_OK) {
                    ESP_LOGW(TAG, "set_config failed: %s",
                             esp_err_to_name(err));
                }
                s_connected = false;
                s_ip[0] = '\0';
                ever_attempted = false;
                last_attempt = 0;
            }
            xSemaphoreGive(s_mux);
        }

        if (cfg.wifi_enabled && cfg.wifi_ssid[0] && !s_connected) {
            uint32_t since = ever_attempted
                                 ? (uint32_t)((now - last_attempt) *
                                              portTICK_PERIOD_MS)
                                 : UINT32_MAX;
            if (since >= 5000) {
                xSemaphoreTake(s_mux, portMAX_DELAY);
                esp_err_t err = esp_wifi_connect();
                xSemaphoreGive(s_mux);
                last_attempt = now;
                ever_attempted = true;
                if (err != ESP_OK && err != ESP_ERR_WIFI_STATE) {
                    ESP_LOGW(TAG, "connect failed: %s", esp_err_to_name(err));
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

esp_err_t wifi_link_init(void)
{
    s_mux = xSemaphoreCreateMutex();
    s_connected = false;
    s_ip[0] = '\0';

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    s_netif = esp_netif_create_default_wifi_sta();
    if (!s_netif) return ESP_FAIL;

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wcfg);
    if (err != ESP_OK) return err;
    err = esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL, NULL);
    if (err != ESP_OK) return err;
    err = esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL, NULL);
    if (err != ESP_OK) return err;

    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) return err;
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) return err;
    err = esp_wifi_set_ps(WIFI_PS_NONE);
    if (err != ESP_OK) return err;
    err = esp_wifi_start();
    if (err != ESP_OK) return err;

    xTaskCreate(wifi_link_task, "wifi_link", 4096, NULL, 4, NULL);
    ESP_LOGI(TAG, "station initialized");
    return ESP_OK;
}

bool wifi_link_is_connected(void)
{
    return s_connected;
}

bool wifi_link_get_ip(char *buf, size_t len)
{
    if (!buf || len == 0) return false;
    if (!s_connected || s_ip[0] == '\0') {
        buf[0] = '\0';
        return false;
    }
    strlcpy(buf, s_ip, len);
    return true;
}

esp_err_t wifi_link_scan_aps(dl_ap_t *out, size_t max, size_t *count,
                             uint16_t *total, uint32_t timeout_ms)
{
    (void)timeout_ms;
    if (!out || !count || !total) return ESP_ERR_INVALID_ARG;
    *count = 0;
    *total = 0;
    esp_err_t err = ESP_OK;
    if (xSemaphoreTake(s_mux, portMAX_DELAY) != pdTRUE) return ESP_FAIL;

    wifi_scan_config_t scan_cfg = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = true,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        /* With Bluetooth enabled the driver requires the default active
         * scan timing (min 0, max 120 ms, passive 360 ms). */
        .scan_time = {
            .active = {
                .min = WIFI_ACTIVE_SCAN_MIN_DEFAULT_TIME,
                .max = WIFI_ACTIVE_SCAN_MAX_DEFAULT_TIME,
            },
            .passive = WIFI_PASSIVE_SCAN_DEFAULT_TIME,
        },
        .home_chan_dwell_time = WIFI_SCAN_HOME_CHANNEL_DWELL_DEFAULT_TIME,
    };
    err = esp_wifi_scan_start(&scan_cfg, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan start failed: %s", esp_err_to_name(err));
        xSemaphoreGive(s_mux);
        return err;
    }

    uint16_t found = 0;
    esp_wifi_scan_get_ap_num(&found);
    *total = found;
    uint16_t want = found;
    if (want > max) want = (uint16_t)max;
    if (want > 0) {
        wifi_ap_record_t *recs = (wifi_ap_record_t *)calloc(want, sizeof(*recs));
        if (!recs) {
            esp_wifi_clear_ap_list();
            xSemaphoreGive(s_mux);
            return ESP_ERR_NO_MEM;
        }
        err = esp_wifi_scan_get_ap_records(&want, recs);
        if (err == ESP_OK) {
            for (uint16_t i = 0; i < want; i++) {
                dl_ap_t *ap = &out[i];
                memset(ap, 0, sizeof(*ap));
                strlcpy(ap->ssid, (const char *)recs[i].ssid, sizeof(ap->ssid));
                snprintf(ap->bssid, sizeof(ap->bssid),
                         "%02x:%02x:%02x:%02x:%02x:%02x",
                         recs[i].bssid[0], recs[i].bssid[1], recs[i].bssid[2],
                         recs[i].bssid[3], recs[i].bssid[4], recs[i].bssid[5]);
                ap->rssi = recs[i].rssi;
                ap->channel = recs[i].primary;
                ap->authmode = recs[i].authmode;
            }
            *count = want;
        }
        free(recs);
    }
    esp_wifi_clear_ap_list();
    xSemaphoreGive(s_mux);
    return err;
}

esp_err_t wifi_link_http_post(const char *body, size_t len, int *http_status)
{
    if (http_status) *http_status = 0;
    dl_config_t cfg;
    config_get(&cfg);
    if (cfg.target_host[0] == '\0') return ESP_ERR_INVALID_STATE;
    const char *path = cfg.target_path[0] ? cfg.target_path : "/ingest";
    char url[160];
    snprintf(url, sizeof(url), "http://%s:%u%s", cfg.target_host,
             (unsigned)cfg.target_port, path);

    esp_http_client_config_t hc = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 5000,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t client = esp_http_client_init(&hc);
    if (!client) return ESP_FAIL;

    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, body, (int)len);

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    if (http_status) *http_status = status;
    if (err == ESP_OK && status >= 200 && status < 300) {
        ESP_LOGI(TAG, "POST %s -> %d (%u bytes)", url, status, (unsigned)len);
    } else {
        ESP_LOGW(TAG, "POST %s failed: %s status=%d", url,
                 esp_err_to_name(err), status);
        if (err == ESP_OK) err = ESP_FAIL;
    }
    esp_http_client_cleanup(client);
    return err;
}
