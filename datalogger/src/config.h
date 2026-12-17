#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DL_DEFAULT_SCAN_MS      5000
#define DL_DEFAULT_SEND_MS      15000
#define DL_DEFAULT_TARGET_PORT  8080
#define DL_DEFAULT_TARGET_PATH  "/ingest"

#define DL_SCAN_MS_MIN    2000
#define DL_SCAN_MS_MAX    60000
#define DL_SEND_MS_MIN    5000
#define DL_SEND_MS_MAX    600000

typedef struct {
    uint32_t scan_ms;
    uint32_t send_ms;
    bool wifi_enabled;
    bool paused;
    char wifi_ssid[33];
    char wifi_pass[65];
    char target_host[64];
    uint16_t target_port;
    char target_path[48];
} dl_config_t;

/* Load persisted settings from NVS (or defaults on first boot). */
void config_init(void);

/* Thread-safe snapshot / mutations. Mutations are persisted to NVS. */
void config_get(dl_config_t *out);
void config_set_scan_ms(uint32_t ms);
void config_set_send_ms(uint32_t ms);
void config_set_wifi_enabled(bool enabled);
void config_set_paused(bool paused);
void config_reset_defaults(void);

/* Apply a JSON command line (from BLE NUS). Writes a JSON reply to reply. */
void config_apply_command(const char *line, char *reply, size_t reply_size);

#ifdef __cplusplus
}
#endif
