#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_EVT_CONFIG_CHANGED BIT0
#define APP_EVT_SCAN_NOW       BIT1
#define APP_EVT_SEND_NOW       BIT2

void app_events_init(void);
EventGroupHandle_t app_events(void);

#ifdef __cplusplus
}
#endif
