#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DL_MAX_APS      32
#define DL_MAX_BLE      48
#define DL_SSID_MAX     33
#define DL_BSSID_MAX    18
#define DL_NAME_MAX     33
#define DL_ADDR_MAX     18
#define DL_ADV_MAX      31

typedef struct {
    char ssid[DL_SSID_MAX];
    char bssid[DL_BSSID_MAX];
    int8_t rssi;
    uint8_t channel;
    uint8_t authmode;
} dl_ap_t;

typedef struct {
    char addr[DL_ADDR_MAX];
    uint8_t addr_type;
    int8_t rssi;
    char name[DL_NAME_MAX];
    uint8_t adv_len;
    uint8_t adv[DL_ADV_MAX];
} dl_ble_t;

#ifdef __cplusplus
}
#endif
