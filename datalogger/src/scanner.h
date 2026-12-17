#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t seq;
    uint32_t ts_ms;
    uint32_t ap_count;
    uint32_t ap_total;
    uint32_t ble_count;
    uint32_t ble_total;
    uint32_t duration_ms;
    bool ok;
} dl_scan_stats_t;

void scanner_init(void);
void scanner_get_stats(dl_scan_stats_t *out);

#ifdef __cplusplus
}
#endif
