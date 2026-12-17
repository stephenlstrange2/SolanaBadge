#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t queue_len;
    uint32_t sent_batches;
    uint32_t sent_records;
    uint32_t dropped_records;
    int last_http_status;
    char last_route[8];    /* wifi / ble / none */
    char last_result[16];  /* ok / failed / no link / empty */
    uint32_t last_send_ok_ms;
} dl_send_stats_t;

void sender_init(void);

/* Takes ownership of an NDJSON scan record line; returns false if dropped. */
bool sender_push_record(char *json_line);

void sender_get_stats(dl_send_stats_t *out);

#ifdef __cplusplus
}
#endif
