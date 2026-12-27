#include "battery.h"
#include "battery_math.h"
#include <string.h>
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

#define BATTERY_ADC_UNIT ADC_UNIT_1
#define BATTERY_ADC_CHANNEL ADC_CHANNEL_5 /* GPIO6, external 12 V divider */
#define BATTERY_ADC_ATTEN ADC_ATTEN_DB_2_5
#define BATTERY_SAMPLES 15
#define BATTERY_ADC_MULTIPLIER 16.44f

static const char *TAG = "battery";

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static bool s_ready;

void battery_init(void)
{
    if (s_ready) {
        return;
    }

    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BATTERY_ADC_UNIT,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_adc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC unit init failed: %s", esp_err_to_name(err));
        return;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_oneshot_config_channel(s_adc, BATTERY_ADC_CHANNEL, &chan_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC channel config failed: %s", esp_err_to_name(err));
        adc_oneshot_del_unit(s_adc);
        s_adc = NULL;
        return;
    }

    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = BATTERY_ADC_UNIT,
        .chan = BATTERY_ADC_CHANNEL,
        .atten = BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC calibration init failed: %s", esp_err_to_name(err));
        adc_oneshot_del_unit(s_adc);
        s_adc = NULL;
        return;
    }

    s_ready = true;
}

esp_err_t battery_measure(tracker_battery_t *out)
{
    if (!out) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t sum_mv = 0;
    for (int i = 0; i < BATTERY_SAMPLES; i++) {
        int raw = 0;
        esp_err_t err = adc_oneshot_read(s_adc, BATTERY_ADC_CHANNEL, &raw);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "ADC read failed: %s", esp_err_to_name(err));
            return err;
        }
        int pin_mv = 0;
        err = adc_cali_raw_to_voltage(s_cali, raw, &pin_mv);
        if (err != ESP_OK || pin_mv < 0) {
            ESP_LOGE(TAG, "ADC calibration failed: %s", esp_err_to_name(err));
            return err != ESP_OK ? err : ESP_ERR_INVALID_RESPONSE;
        }
        sum_mv += (uint32_t)pin_mv;
    }

    float mv = ((float)sum_mv / (float)BATTERY_SAMPLES) * BATTERY_ADC_MULTIPLIER;
    if (mv > (float)UINT16_MAX) {
        mv = (float)UINT16_MAX;
    }
    out->mv = (uint16_t)(mv + 0.5f);
    out->percent = battery_percent_ocv(out->mv);
    out->valid = true;
    return ESP_OK;
}
