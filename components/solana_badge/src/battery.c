#include "solana_badge/battery.h"
#include "solana_badge/board.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

static const char *TAG = "battery";

#define SAMPLES 16

static adc_oneshot_unit_handle_t s_unit;
static adc_cali_handle_t s_cali;

esp_err_t battery_init(void)
{
    const adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BATTERY_ADC_UNIT,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_unit);
    if (err != ESP_OK) return err;

    const adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_oneshot_config_channel(s_unit, BATTERY_ADC_CHAN, &chan_cfg);
    if (err != ESP_OK) return err;

    const adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = BATTERY_ADC_UNIT,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "calibration unavailable (%s), raw-only",
                 esp_err_to_name(err));
        s_cali = NULL;
    }
    ESP_LOGI(TAG, "VSYS sense on GPIO%d (ADC1_CH0, x%.0f divider)",
             PIN_BATTERY, BATTERY_DIVIDER);
    return ESP_OK;
}

int battery_read_mv(void)
{
    if (!s_unit) return -1;
    int raw = 0, sum = 0;
    for (int i = 0; i < SAMPLES; i++) {
        if (adc_oneshot_read(s_unit, BATTERY_ADC_CHAN, &raw) != ESP_OK) {
            return -1;
        }
        sum += raw;
    }
    raw = sum / SAMPLES;

    int mv = 0;
    if (s_cali &&
        adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) {
        return (int)(mv * BATTERY_DIVIDER);
    }
    /* Fallback: ~3.1 V full scale at 12 dB / 12 bit, uncalibrated. */
    return (int)(raw * 3100.0f / 4095.0f * BATTERY_DIVIDER);
}