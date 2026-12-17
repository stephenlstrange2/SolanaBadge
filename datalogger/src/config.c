#include "config.h"
#include "app_events.h"
#include "ble_link.h"
#include "scanner.h"
#include "sender.h"
#include "wifi_link.h"
#include "solana_badge/battery.h"

#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "config";
static const char *NVS_NS = "dlog";

static SemaphoreHandle_t s_mux;
static dl_config_t s_cfg;
static nvs_handle_t s_nvs;
static bool s_nvs_ok;

static void set_defaults(dl_config_t *c)
{
    memset(c, 0, sizeof(*c));
    c->scan_ms = DL_DEFAULT_SCAN_MS;
    c->send_ms = DL_DEFAULT_SEND_MS;
    c->wifi_enabled = false;
    c->paused = false;
    c->target_port = DL_DEFAULT_TARGET_PORT;
    strlcpy(c->target_path, DL_DEFAULT_TARGET_PATH, sizeof(c->target_path));
}

static uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void load_from_nvs(dl_config_t *c)
{
    uint32_t u32;
    uint8_t u8;
    size_t len;

    if (nvs_get_u32(s_nvs, "scan_ms", &u32) == ESP_OK)
        c->scan_ms = clamp_u32(u32, DL_SCAN_MS_MIN, DL_SCAN_MS_MAX);
    if (nvs_get_u32(s_nvs, "send_ms", &u32) == ESP_OK)
        c->send_ms = clamp_u32(u32, DL_SEND_MS_MIN, DL_SEND_MS_MAX);
    if (nvs_get_u8(s_nvs, "wifi_en", &u8) == ESP_OK)
        c->wifi_enabled = u8 != 0;
    if (nvs_get_u8(s_nvs, "paused", &u8) == ESP_OK)
        c->paused = u8 != 0;

    len = sizeof(c->wifi_ssid);
    if (nvs_get_str(s_nvs, "ssid", c->wifi_ssid, &len) != ESP_OK)
        c->wifi_ssid[0] = '\0';
    len = sizeof(c->wifi_pass);
    if (nvs_get_str(s_nvs, "pass", c->wifi_pass, &len) != ESP_OK)
        c->wifi_pass[0] = '\0';
    len = sizeof(c->target_host);
    if (nvs_get_str(s_nvs, "host", c->target_host, &len) != ESP_OK)
        c->target_host[0] = '\0';
    if (nvs_get_u32(s_nvs, "port", &u32) == ESP_OK && u32 > 0 && u32 <= 65535)
        c->target_port = (uint16_t)u32;
    len = sizeof(c->target_path);
    if (nvs_get_str(s_nvs, "path", c->target_path, &len) != ESP_OK)
        strlcpy(c->target_path, DL_DEFAULT_TARGET_PATH,
                sizeof(c->target_path));
    if (c->target_host[0] && c->target_path[0] != '/') {
        size_t plen = strnlen(c->target_path, sizeof(c->target_path) - 1);
        if (plen < sizeof(c->target_path) - 1) {
            memmove(c->target_path + 1, c->target_path, plen + 1);
            c->target_path[0] = '/';
        }
    }
}

static void save_locked(void)
{
    if (!s_nvs_ok) return;
    nvs_set_u32(s_nvs, "scan_ms", s_cfg.scan_ms);
    nvs_set_u32(s_nvs, "send_ms", s_cfg.send_ms);
    nvs_set_u8(s_nvs, "wifi_en", s_cfg.wifi_enabled ? 1 : 0);
    nvs_set_u8(s_nvs, "paused", s_cfg.paused ? 1 : 0);
    nvs_set_str(s_nvs, "ssid", s_cfg.wifi_ssid);
    nvs_set_str(s_nvs, "pass", s_cfg.wifi_pass);
    nvs_set_str(s_nvs, "host", s_cfg.target_host);
    nvs_set_u32(s_nvs, "port", s_cfg.target_port);
    nvs_set_str(s_nvs, "path", s_cfg.target_path);
    esp_err_t err = nvs_commit(s_nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS commit failed: %s", esp_err_to_name(err));
    }
}

void config_init(void)
{
    s_mux = xSemaphoreCreateMutex();
    set_defaults(&s_cfg);

    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &s_nvs);
    if (err == ESP_OK) {
        s_nvs_ok = true;
        load_from_nvs(&s_cfg);
    } else {
        s_nvs_ok = false;
        ESP_LOGW(TAG, "NVS open failed (%s); using RAM defaults",
                 esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "scan_ms=%lu send_ms=%lu wifi=%s ssid='%s' target='%s:%u%s'",
             (unsigned long)s_cfg.scan_ms, (unsigned long)s_cfg.send_ms,
             s_cfg.wifi_enabled ? "on" : "off", s_cfg.wifi_ssid,
             s_cfg.target_host, s_cfg.target_port, s_cfg.target_path);
}

void config_get(dl_config_t *out)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    *out = s_cfg;
    xSemaphoreGive(s_mux);
}

void config_set_scan_ms(uint32_t ms)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_cfg.scan_ms = clamp_u32(ms, DL_SCAN_MS_MIN, DL_SCAN_MS_MAX);
    save_locked();
    xSemaphoreGive(s_mux);
    xEventGroupSetBits(app_events(), APP_EVT_CONFIG_CHANGED);
}

void config_set_send_ms(uint32_t ms)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_cfg.send_ms = clamp_u32(ms, DL_SEND_MS_MIN, DL_SEND_MS_MAX);
    save_locked();
    xSemaphoreGive(s_mux);
    xEventGroupSetBits(app_events(), APP_EVT_CONFIG_CHANGED);
}

void config_set_wifi_enabled(bool enabled)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_cfg.wifi_enabled = enabled;
    save_locked();
    xSemaphoreGive(s_mux);
    xEventGroupSetBits(app_events(), APP_EVT_CONFIG_CHANGED);
}

void config_set_paused(bool paused)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    s_cfg.paused = paused;
    save_locked();
    xSemaphoreGive(s_mux);
    xEventGroupSetBits(app_events(), APP_EVT_CONFIG_CHANGED);
}

void config_reset_defaults(void)
{
    xSemaphoreTake(s_mux, portMAX_DELAY);
    set_defaults(&s_cfg);
    save_locked();
    xSemaphoreGive(s_mux);
    xEventGroupSetBits(app_events(), APP_EVT_CONFIG_CHANGED);
}

static cJSON *make_reply(bool ok)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddBoolToObject(r, "ok", ok);
    return r;
}

static cJSON *status_object(void)
{
    dl_config_t cfg;
    config_get(&cfg);
    dl_scan_stats_t sc;
    scanner_get_stats(&sc);
    dl_send_stats_t sd;
    sender_get_stats(&sd);
    char ip[16] = {0};
    wifi_link_get_ip(ip, sizeof(ip));

    cJSON *r = make_reply(true);
    cJSON_AddStringToObject(r, "type", "status");
    cJSON_AddNumberToObject(r, "scan_ms", cfg.scan_ms);
    cJSON_AddNumberToObject(r, "send_ms", cfg.send_ms);
    cJSON_AddBoolToObject(r, "paused", cfg.paused);
    cJSON_AddBoolToObject(r, "wifi_enabled", cfg.wifi_enabled);
    cJSON_AddBoolToObject(r, "wifi_connected", wifi_link_is_connected());
    cJSON_AddStringToObject(r, "ip", ip);
    cJSON_AddStringToObject(r, "ssid", cfg.wifi_ssid);
    cJSON_AddStringToObject(r, "target_host", cfg.target_host);
    cJSON_AddNumberToObject(r, "target_port", cfg.target_port);
    cJSON_AddStringToObject(r, "target_path", cfg.target_path);
    cJSON_AddBoolToObject(r, "ble_connected", ble_link_is_connected());
    cJSON_AddBoolToObject(r, "ble_subscribed", ble_link_is_subscribed());
    cJSON_AddNumberToObject(r, "battery_mv", battery_read_mv());
    cJSON_AddNumberToObject(r, "scan_seq", sc.seq);
    cJSON_AddNumberToObject(r, "last_ap_count", sc.ap_count);
    cJSON_AddNumberToObject(r, "last_ap_total", sc.ap_total);
    cJSON_AddNumberToObject(r, "last_ble_count", sc.ble_count);
    cJSON_AddNumberToObject(r, "last_ble_total", sc.ble_total);
    cJSON_AddNumberToObject(r, "queue", sd.queue_len);
    cJSON_AddNumberToObject(r, "sent_batches", sd.sent_batches);
    cJSON_AddNumberToObject(r, "sent_records", sd.sent_records);
    cJSON_AddNumberToObject(r, "dropped_records", sd.dropped_records);
    cJSON_AddStringToObject(r, "last_route", sd.last_route);
    cJSON_AddStringToObject(r, "last_result", sd.last_result);
    cJSON_AddNumberToObject(r, "last_http_status", sd.last_http_status);
    return r;
}

static void reply_error(char *reply, size_t reply_size, const char *msg)
{
    cJSON *r = make_reply(false);
    cJSON_AddStringToObject(r, "error", msg);
    char *s = cJSON_PrintUnformatted(r);
    if (s) {
        strlcpy(reply, s, reply_size);
        cJSON_free(s);
    }
    cJSON_Delete(r);
}

void config_apply_command(const char *line, char *reply, size_t reply_size)
{
    if (!reply || reply_size == 0) return;
    reply[0] = '\0';

    cJSON *root = cJSON_Parse(line);
    if (!root) {
        reply_error(reply, reply_size, "invalid json");
        return;
    }
    const cJSON *cmd_item = cJSON_GetObjectItemCaseSensitive(root, "cmd");
    if (!cJSON_IsString(cmd_item) || !cmd_item->valuestring) {
        reply_error(reply, reply_size, "missing cmd");
        cJSON_Delete(root);
        return;
    }
    const char *cmd = cmd_item->valuestring;
    cJSON *res = NULL;

    if (strcmp(cmd, "status") == 0) {
        res = status_object();
    } else if (strcmp(cmd, "set") == 0) {
        const cJSON *scan = cJSON_GetObjectItemCaseSensitive(root, "scan_ms");
        const cJSON *send = cJSON_GetObjectItemCaseSensitive(root, "send_ms");
        bool bad = false;
        xSemaphoreTake(s_mux, portMAX_DELAY);
        if (scan) {
            if (!cJSON_IsNumber(scan) || scan->valuedouble < DL_SCAN_MS_MIN ||
                scan->valuedouble > DL_SCAN_MS_MAX) {
                bad = true;
            } else {
                s_cfg.scan_ms = (uint32_t)scan->valuedouble;
            }
        }
        if (send) {
            if (!cJSON_IsNumber(send) || send->valuedouble < DL_SEND_MS_MIN ||
                send->valuedouble > DL_SEND_MS_MAX) {
                bad = true;
            } else {
                s_cfg.send_ms = (uint32_t)send->valuedouble;
            }
        }
        if (!bad) save_locked();
        xSemaphoreGive(s_mux);
        if (bad) {
            reply_error(reply, reply_size, "out of range");
        } else {
            xEventGroupSetBits(app_events(), APP_EVT_CONFIG_CHANGED);
            res = status_object();
        }
    } else if (strcmp(cmd, "wifi") == 0) {
        const cJSON *ssid = cJSON_GetObjectItemCaseSensitive(root, "ssid");
        const cJSON *pass = cJSON_GetObjectItemCaseSensitive(root, "pass");
        const cJSON *enable = cJSON_GetObjectItemCaseSensitive(root, "enable");
        const cJSON *host = cJSON_GetObjectItemCaseSensitive(root, "host");
        const cJSON *port = cJSON_GetObjectItemCaseSensitive(root, "port");
        const cJSON *path = cJSON_GetObjectItemCaseSensitive(root, "path");
        bool bad = false;
        xSemaphoreTake(s_mux, portMAX_DELAY);
        if (ssid) {
            if (!cJSON_IsString(ssid) ||
                strlen(ssid->valuestring) >= sizeof(s_cfg.wifi_ssid)) {
                bad = true;
            } else {
                strlcpy(s_cfg.wifi_ssid, ssid->valuestring,
                        sizeof(s_cfg.wifi_ssid));
                s_cfg.wifi_enabled = true;
            }
        }
        if (pass) {
            if (!cJSON_IsString(pass) ||
                strlen(pass->valuestring) >= sizeof(s_cfg.wifi_pass)) {
                bad = true;
            } else {
                strlcpy(s_cfg.wifi_pass, pass->valuestring,
                        sizeof(s_cfg.wifi_pass));
            }
        }
        if (enable) {
            if (!cJSON_IsBool(enable)) bad = true;
            else s_cfg.wifi_enabled = cJSON_IsTrue(enable);
        }
        if (host) {
            if (!cJSON_IsString(host) ||
                strlen(host->valuestring) >= sizeof(s_cfg.target_host)) {
                bad = true;
            } else {
                strlcpy(s_cfg.target_host, host->valuestring,
                        sizeof(s_cfg.target_host));
            }
        }
        if (port) {
            if (!cJSON_IsNumber(port) || port->valuedouble < 1 ||
                port->valuedouble > 65535) {
                bad = true;
            } else {
                s_cfg.target_port = (uint16_t)port->valuedouble;
            }
        }
        if (path) {
            if (!cJSON_IsString(path) ||
                strlen(path->valuestring) >= sizeof(s_cfg.target_path)) {
                bad = true;
            } else {
                strlcpy(s_cfg.target_path, path->valuestring,
                        sizeof(s_cfg.target_path));
            }
        }
        if (!bad) save_locked();
        xSemaphoreGive(s_mux);
        if (bad) {
            reply_error(reply, reply_size, "invalid wifi field");
        } else {
            xEventGroupSetBits(app_events(), APP_EVT_CONFIG_CHANGED);
            res = status_object();
        }
    } else if (strcmp(cmd, "pause") == 0) {
        const cJSON *paused = cJSON_GetObjectItemCaseSensitive(root, "paused");
        if (!cJSON_IsBool(paused)) {
            reply_error(reply, reply_size, "paused must be bool");
        } else {
            config_set_paused(cJSON_IsTrue(paused));
            res = make_reply(true);
            cJSON_AddBoolToObject(res, "paused", cJSON_IsTrue(paused));
        }
    } else if (strcmp(cmd, "scan") == 0) {
        xEventGroupSetBits(app_events(), APP_EVT_SCAN_NOW);
        res = make_reply(true);
        cJSON_AddStringToObject(res, "queued", "scan");
    } else if (strcmp(cmd, "send") == 0) {
        xEventGroupSetBits(app_events(), APP_EVT_SEND_NOW);
        res = make_reply(true);
        cJSON_AddStringToObject(res, "queued", "send");
    } else if (strcmp(cmd, "reset") == 0) {
        config_reset_defaults();
        res = make_reply(true);
        cJSON_AddStringToObject(res, "reset", "defaults");
    } else {
        reply_error(reply, reply_size, "unknown cmd");
    }

    if (res) {
        char *s = cJSON_PrintUnformatted(res);
        if (s) {
            strlcpy(reply, s, reply_size);
            cJSON_free(s);
        }
        cJSON_Delete(res);
    }
    cJSON_Delete(root);
}
