#include "solana_badge/mic.h"
#include "solana_badge/board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2s_pdm.h"
#include "esp_log.h"
#include <math.h>
#include <stdatomic.h>

static const char *TAG = "mic";

#define FRAMES_PER_READ 128   /* 256 int16 samples, stereo interleaved */

static i2s_chan_handle_t s_rx;
static atomic_int s_level_l, s_level_r;

void mic_levels(int *left, int *right)
{
    if (left)  *left  = atomic_load(&s_level_l);
    if (right) *right = atomic_load(&s_level_r);
}

static int level_from_rms(float rms)
{
    if (rms < 1.0f) return 0;
    float db = 20.0f * log10f(rms / 32768.0f);
    int pct = (int)((db + 58.0f) / 58.0f * 100.0f);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return pct;
}

static void mic_task(void *arg)
{
    static int16_t buf[FRAMES_PER_READ * 2];
    for (;;) {
        size_t got = 0;
        if (i2s_channel_read(s_rx, buf, sizeof(buf), &got,
                             pdMS_TO_TICKS(100)) != ESP_OK) {
            continue;
        }
        size_t frames = got / (2 * sizeof(int16_t));
        if (frames < 4) continue;

        int64_t sum_l = 0, sum_r = 0;
        for (size_t i = 0; i < frames; i++) {
            int32_t l = buf[2 * i];
            int32_t r = buf[2 * i + 1];
            sum_l += l * l;
            sum_r += r * r;
        }
        float rms_l = sqrtf((float)(sum_l / (int64_t)frames));
        float rms_r = sqrtf((float)(sum_r / (int64_t)frames));
        atomic_store(&s_level_l, level_from_rms(rms_l));
        atomic_store(&s_level_r, level_from_rms(rms_r));
    }
}

esp_err_t mic_init(void)
{
    i2s_chan_config_t chan_cfg =
        I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    esp_err_t err = i2s_new_channel(&chan_cfg, NULL, &s_rx);
    if (err != ESP_OK) return err;

    i2s_pdm_rx_config_t pdm_cfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(MIC_SAMPLE_RATE),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                   I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .clk = PIN_MIC_CLK,
            .din = PIN_MIC_DATA,
            .invert_flags = { .clk_inv = false },
        },
    };
    err = i2s_channel_init_pdm_rx_mode(s_rx, &pdm_cfg);
    if (err != ESP_OK) return err;
    err = i2s_channel_enable(s_rx);
    if (err != ESP_OK) return err;

    xTaskCreate(mic_task, "mic", 4096, NULL, 6, NULL);
    ESP_LOGI(TAG, "PDM RX stereo @ %d Hz (CLK=%d DATA=%d)",
             MIC_SAMPLE_RATE, PIN_MIC_CLK, PIN_MIC_DATA);
    return ESP_OK;
}