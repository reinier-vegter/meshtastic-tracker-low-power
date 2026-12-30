#include "battery.h"
#include "battery_math.h"
#include <string.h>
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BATTERY_SAMPLES 15

static const char *TAG = "battery";

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static bool s_ready;
static int s_ctrl_gpio = -1;
static bool s_ctrl_active_high;
static bool s_ctrl_pullup;

static void battery_ctrl_config(bool pull_up)
{
    const gpio_config_t io_cfg = {
        .pin_bit_mask = 1ULL << s_ctrl_gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = pull_up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = pull_up ? GPIO_PULLDOWN_DISABLE : GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_cfg);
}

static void battery_divider_power(bool on)
{
    if (s_ctrl_gpio < 0) {
        return;
    }
    const gpio_num_t pin = (gpio_num_t)s_ctrl_gpio;
    if (s_ctrl_pullup) {
        /* Meshtastic ADC_USE_PULLUP: bias the divider control pin instead of
         * actively sourcing it. Release to pull-down; enable by driving the
         * inverse of the pulled-up level. */
        if (!on) {
            battery_ctrl_config(false);
            return;
        }
        battery_ctrl_config(true);
        const int level = gpio_get_level(pin);
        const gpio_config_t out_cfg = {
            .pin_bit_mask = 1ULL << s_ctrl_gpio,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&out_cfg);
        gpio_set_level(pin, level ? 0 : 1);
        return;
    }
    gpio_set_level(pin, (on == s_ctrl_active_high) ? 1 : 0);
}

static adc_atten_t atten_from_db(float db)
{
    if (db == 0.0f) {
        return ADC_ATTEN_DB_0;
    }
    if (db == 2.5f) {
        return ADC_ATTEN_DB_2_5;
    }
    if (db == 6.0f) {
        return ADC_ATTEN_DB_6;
    }
    return ADC_ATTEN_DB_12;
}

void battery_init(const tracker_config_t *cfg)
{
    if (s_ready || cfg == NULL || !cfg->battery_enabled) {
        return;
    }

    if (cfg->battery_ctrl_gpio >= 0) {
        s_ctrl_gpio = cfg->battery_ctrl_gpio;
        s_ctrl_active_high = cfg->battery_ctrl_active_high;
        s_ctrl_pullup = cfg->battery_ctrl_pullup;
        if (!s_ctrl_pullup) {
            const gpio_config_t io_cfg = {
                .pin_bit_mask = 1ULL << s_ctrl_gpio,
                .mode = GPIO_MODE_OUTPUT,
                .pull_up_en = GPIO_PULLUP_DISABLE,
                .pull_down_en = GPIO_PULLDOWN_DISABLE,
                .intr_type = GPIO_INTR_DISABLE,
            };
            gpio_config(&io_cfg);
        }
        battery_divider_power(false);
    }

    const adc_unit_t adc_unit = (adc_unit_t)cfg->battery_adc_unit;
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = adc_unit,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_adc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC unit init failed: %s", esp_err_to_name(err));
        return;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = atten_from_db(cfg->battery_adc_atten_db),
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_oneshot_config_channel(s_adc, (adc_channel_t)cfg->battery_adc_channel, &chan_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC channel config failed: %s", esp_err_to_name(err));
        adc_oneshot_del_unit(s_adc);
        s_adc = NULL;
        return;
    }

#if defined(CONFIG_IDF_TARGET_ESP32)
    adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = adc_unit,
        .atten = atten_from_db(cfg->battery_adc_atten_db),
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .default_vref = 1100,
    };
    err = adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali);
#else
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = adc_unit,
        .chan = (adc_channel_t)cfg->battery_adc_channel,
        .atten = atten_from_db(cfg->battery_adc_atten_db),
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali);
#endif
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ADC calibration init failed: %s", esp_err_to_name(err));
        adc_oneshot_del_unit(s_adc);
        s_adc = NULL;
        return;
    }

    s_ready = true;
}

esp_err_t battery_measure(const tracker_config_t *cfg, tracker_battery_t *out)
{
    if (!cfg || !out) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!cfg->battery_enabled) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    battery_divider_power(true);
    vTaskDelay(pdMS_TO_TICKS(10));

    uint32_t sum_mv = 0;
    esp_err_t err = ESP_OK;
    for (int i = 0; i < BATTERY_SAMPLES; i++) {
        int raw = 0;
        err = adc_oneshot_read(s_adc, (adc_channel_t)cfg->battery_adc_channel, &raw);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "ADC read failed: %s", esp_err_to_name(err));
            break;
        }
        int pin_mv = 0;
        err = adc_cali_raw_to_voltage(s_cali, raw, &pin_mv);
        if (err != ESP_OK || pin_mv < 0) {
            ESP_LOGE(TAG, "ADC calibration failed: %s", esp_err_to_name(err));
            if (err == ESP_OK) {
                err = ESP_ERR_INVALID_RESPONSE;
            }
            break;
        }
        sum_mv += (uint32_t)pin_mv;
    }
    battery_divider_power(false);
    if (err != ESP_OK) {
        return err;
    }

    float mv = ((float)sum_mv / (float)BATTERY_SAMPLES) * cfg->battery_adc_multiplier;
    if (mv > (float)UINT16_MAX) {
        mv = (float)UINT16_MAX;
    }
    out->mv = (uint16_t)(mv + 0.5f);
    out->percent = battery_percent_ocv(out->mv, cfg->ocv_mv, cfg->ocv_points);
    out->valid = true;
    return ESP_OK;
}
