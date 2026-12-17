#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "dl_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bring up Wi-Fi station and the connection manager task. */
esp_err_t wifi_link_init(void);

bool wifi_link_is_connected(void);
bool wifi_link_get_ip(char *buf, size_t len);

/* Active Wi-Fi AP scan (serialized with connect/reconnect). */
esp_err_t wifi_link_scan_aps(dl_ap_t *out, size_t max, size_t *count,
                             uint16_t *total, uint32_t timeout_ms);

/* POST JSON body to the configured http://host:port/path. */
esp_err_t wifi_link_http_post(const char *body, size_t len, int *http_status);

#ifdef __cplusplus
}
#endif
