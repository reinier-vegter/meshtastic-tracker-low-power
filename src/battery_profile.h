#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

/* Battery/power-source flavours. Each flavour bundles the sensing hardware,
 * OCV curve, charging-detection thresholds and low-battery policy. */
typedef struct {
    bool enabled;
    bool explicit_wiring; /* external divider profile: keep gpio/channel/ctrl from this profile */
    uint8_t gpio;
    uint8_t adc_channel;
    int8_t ctrl_gpio;
    bool ctrl_active_high;
    float adc_atten_db;
    float adc_multiplier;
    uint8_t ocv_points;
    uint16_t ocv_mv[TRACKER_OCV_POINTS_MAX];
    uint16_t charging_enter_mv;
    uint16_t charging_exit_mv;
    uint16_t absent_mv;
    uint8_t low_batt_pct;
    uint8_t low_batt_recovery_delta_pct;
    bool low_batt_hard_off;
    uint32_t low_batt_recheck_s;
    uint8_t low_batt_confirm_count;
    uint16_t low_batt_confirm_delay_s;
} tracker_battery_profile_t;

/* Fills *out from the named flavour:
 *   "none", "liion_usb", "liion_solar", "lead_acid_12v", "agm_gel_12v".
 * Returns false for an unknown name or NULL arguments. */
bool battery_profile_load(const char *type, tracker_battery_profile_t *out);
