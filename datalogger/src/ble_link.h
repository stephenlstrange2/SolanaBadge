#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "dl_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start NimBLE: NUS GATT server + advertiser, and scan support. */
esp_err_t ble_link_init(void);

bool ble_link_is_ready(void);
bool ble_link_is_connected(void);
bool ble_link_is_subscribed(void);

/* Send bytes to the subscribed NUS client (chunked to ATT MTU). */
esp_err_t ble_link_send(const char *data, size_t len);

/* Collect BLE advertisements for duration_ms. Blocking; caller supplies
 * storage. Duplicate addresses are merged (RSSI kept strongest). */
esp_err_t ble_link_scan(uint32_t duration_ms, dl_ble_t *out, size_t max,
                        size_t *count, uint32_t *total_seen);

/* Pop one complete newline-terminated command line from the NUS RX side. */
bool ble_link_pop_line(char *out, size_t max, TickType_t wait);

#ifdef __cplusplus
}
#endif
