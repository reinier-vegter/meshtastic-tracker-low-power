#include "battery_profile.h"

#include <string.h>

#define BATTERY_OCV_POINTS 11
#define BATTERY_CONFIRM_COUNT 3
#define BATTERY_CONFIRM_DELAY_S 60
#define BATTERY_RECHECK_S 3600

/* Heltec V4 on-board 1S Li-ion/LiPo. */
static const uint16_t OCV_LIION[BATTERY_OCV_POINTS] = {
    4190, 4050, 3990, 3890, 3800, 3720, 3630, 3530, 3420, 3300, 3100,
};

/* 12 V flooded/wet-cell lead-acid, standard BCI chart (12.65/12.45/12.24/12.06/11.89 V). */
static const uint16_t OCV_FLOODED[BATTERY_OCV_POINTS] = {
    12650, 12570, 12490, 12410, 12320, 12240, 12170, 12100, 12020, 11960, 11890,
};

/* Generic 12 V AGM/gel approximation (100 % ~12.85 V, 75 % ~12.6 V, 50 % 12.30 V,
 * 25 % ~12.0 V, 0 % 11.80 V). Manufacturer charts vary and can be overridden. */
static const uint16_t OCV_AGM_GEL[BATTERY_OCV_POINTS] = {
    12850, 12750, 12650, 12540, 12420, 12300, 12180, 12060, 11960, 11880, 11800,
};

static void set_common(tracker_battery_profile_t *p)
{
    memset(p, 0, sizeof(*p));
    p->ocv_points = BATTERY_OCV_POINTS;
    p->low_batt_confirm_count = BATTERY_CONFIRM_COUNT;
    p->low_batt_confirm_delay_s = BATTERY_CONFIRM_DELAY_S;
    p->low_batt_recheck_s = BATTERY_RECHECK_S;
    p->low_batt_recovery_delta_pct = 5;
}

static void set_liion(tracker_battery_profile_t *p)
{
    p->enabled = true;
    p->gpio = 1;
    p->adc_channel = 0;
    p->ctrl_gpio = 37;
    p->ctrl_active_high = true;
    p->adc_atten_db = 2.5f;
    p->adc_multiplier = 5.1205f; /* 4.9 * 1.045 (Meshtastic Heltec V4 default) */
    memcpy(p->ocv_mv, OCV_LIION, sizeof(OCV_LIION));
    p->charging_enter_mv = 0; /* disabled: charger CV equals full-cell OCV */
    p->charging_exit_mv = 0;
    p->low_batt_pct = 0;
}

static void set_lead_acid_hw(tracker_battery_profile_t *p, const uint16_t *ocv)
{
    p->enabled = true;
    p->explicit_wiring = true;
    p->gpio = 6;
    p->adc_channel = 5;
    p->ctrl_gpio = -1;
    p->ctrl_active_high = true;
    p->adc_atten_db = 2.5f;
    p->adc_multiplier = 16.44f; /* calibrated 12 V divider (nominal 16.1) */
    memcpy(p->ocv_mv, ocv, BATTERY_OCV_POINTS * sizeof(uint16_t));
    p->charging_enter_mv = 13200;
    p->charging_exit_mv = 13000;
    p->absent_mv = 6000;
    p->low_batt_pct = 10;
    p->low_batt_recovery_delta_pct = 10;
}

bool battery_profile_load(const char *type, tracker_battery_profile_t *out)
{
    if (!type || !out) {
        return false;
    }
    set_common(out);

    if (strcmp(type, "none") == 0) {
        return true;
    }
    if (strcmp(type, "liion_usb") == 0) {
        set_liion(out);
        out->absent_mv = 2600; /* Heltec with no battery reads ~2200 mV */
        return true;
    }
    if (strcmp(type, "liion_solar") == 0) {
        set_liion(out);
        out->absent_mv = 0; /* treat deep discharge as low battery so it can recover */
        return true;
    }
    if (strcmp(type, "lead_acid_12v") == 0) {
        set_lead_acid_hw(out, OCV_FLOODED);
        return true;
    }
    if (strcmp(type, "agm_gel_12v") == 0) {
        set_lead_acid_hw(out, OCV_AGM_GEL);
        return true;
    }
    return false;
}
