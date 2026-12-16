/*
 * Stereo PDM microphones (2x SPH0641LM4H) on one shared data line:
 * CLK = GPIO47, DATA = GPIO48. MK1 SELECT=GND, MK2 SELECT=3V3, so the
 * ESP32-S3 PDM RX peripheral in STEREO slot mode separates the two
 * channels by clock edge — no extra wiring needed.
 *
 * A capture task reads 16-bit frames at 16 kHz and publishes a
 * 0..100 level per channel (dBFS mapped like the factory test kit:
 * -58 dB..0 dB -> 0..100). Extend mic_task() if you want raw audio
 * (recording, FFT, ...).
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Init I2S PDM RX + level task. */
esp_err_t mic_init(void);

/* Latest levels, 0..100. Safe to call from any task. */
void mic_levels(int *left, int *right);

#ifdef __cplusplus
}
#endif