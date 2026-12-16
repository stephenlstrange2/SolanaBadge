/*
 * Battery / VSYS monitor: GPIO1 = ADC1_CH0, VSYS through a 2k2:2k2
 * divider, so VSYS = measured_mV * 2. Uses the IDF oneshot driver with
 * curve-fitting calibration for real millivolts.
 *
 * VSYS is USB 5V (minus Schottky drop) when plugged, battery otherwise.
 * A Li-Po cell reads roughly 3.3 V (empty) .. 4.2 V (full).
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t battery_init(void);

/* Averaged VSYS in millivolts, or -1 on read failure. */
int battery_read_mv(void);

#ifdef __cplusplus
}
#endif