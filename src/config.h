#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define TRACKER_CHANNEL_NAME_MAX 32
#define TRACKER_PSK_MAX_LEN 32
#define TRACKER_LONG_NAME_MAX 40
#define TRACKER_SHORT_NAME_MAX 5
#define TRACKER_LORA_REGION_MAX 16
#define TRACKER_OCV_POINTS_MAX 16

typedef enum {
    TRACKER_FEM_AUTO = 0,
    TRACKER_FEM_GC1109 = 1,
    TRACKER_FEM_KCT8103L = 2,
} tracker_fem_t;

typedef enum {
    TRACKER_GNSS_STANDBY = 0,
    TRACKER_GNSS_POWER_DOWN = 1,
} tracker_gnss_strategy_t;

typedef struct {
    char channel_name[TRACKER_CHANNEL_NAME_MAX];
    uint8_t psk[TRACKER_PSK_MAX_LEN];
    uint8_t psk_len;

    uint32_t freq_hz;
    float bw_khz;
    uint8_t sf;
    uint8_t cr;
    uint8_t sync_word;
    uint16_t preamble_len;
    int8_t tx_power_dbm;
    uint8_t hop_limit;
    char lora_region[TRACKER_LORA_REGION_MAX];

    uint32_t node_num;
    char long_name[TRACKER_LONG_NAME_MAX];
    char short_name[TRACKER_SHORT_NAME_MAX];

    uint32_t interval_default_s;
    uint32_t interval_fast_s;
    uint32_t move_threshold_m;
    uint32_t nodeinfo_heartbeat_s;

    bool battery_enabled;
    uint8_t battery_gpio;
    uint8_t battery_adc_unit; /* ESP-IDF adc_unit_t: 0 = ADC1, 1 = ADC2 */
    uint8_t battery_adc_channel;
    int8_t battery_ctrl_gpio;
    bool battery_ctrl_active_high;
    bool battery_ctrl_pullup; /* use internal pull-up/pull-down instead of driving output */
    float battery_adc_atten_db;
    float battery_adc_multiplier;
    uint8_t ocv_points;
    uint16_t ocv_mv[TRACKER_OCV_POINTS_MAX];

    bool battery_charging_detect; /* voltage-latch charging detection enabled */
    uint16_t charging_enter_mv;
    uint16_t charging_exit_mv;

    uint16_t battery_absent_mv; /* below this = no battery detected, 0 = disabled */
    uint8_t battery_low_batt_pct; /* configured cutoff percentage (0-95) */
    uint8_t low_batt_recovery_delta_pct; /* recovery percentage points above cutoff */
    uint16_t low_batt_mv;         /* derived cutoff voltage */
    uint16_t low_batt_recovery_mv; /* derived recovery voltage (cutoff + delta %) */
    bool low_batt_hard_off;       /* 1 = permanent deep sleep instead of rechecks */
    uint32_t low_batt_recheck_s;  /* low-battery recheck interval (seconds) */
    uint8_t low_batt_confirm_count;
    uint16_t low_batt_confirm_delay_s;

    uint16_t ota_window_s;
    uint16_t ota_progress_timeout_s;
    uint32_t ota_passkey;

    uint16_t gnss_timeout_s;
    uint16_t gnss_cold_timeout_s;
    tracker_gnss_strategy_t gnss_strategy_fast; /* after fast (charging/moved/hold) cycle */
    tracker_gnss_strategy_t gnss_strategy_slow; /* after slow cycle */
    tracker_fem_t fem;
} tracker_config_t;

/* Fills cfg from the compiled-in config/tracker_local.h.
 * Returns ESP_ERR_INVALID_ARG if the PSK string is malformed (cfg still populated). */
esp_err_t config_load(tracker_config_t *cfg);

/* Validates channel, PSK, node identity and radio/interval parameters. */
bool config_is_valid(const tracker_config_t *cfg);

/* Validates the 6-digit BLE OTA passkey separately from config_is_valid();
 * an invalid passkey disables only BLE OTA, not normal tracker operation. */
bool config_ota_passkey_valid(uint32_t passkey);

/* Parses a PSK string into bytes: hex (2, 32 or 64 digits) or Meshtastic
 * base64 (padded, standard or URL-safe alphabet) decoding to 1, 16 or 32 bytes. */
esp_err_t config_parse_psk(const char *text, uint8_t out[TRACKER_PSK_MAX_LEN], uint8_t *out_len);
