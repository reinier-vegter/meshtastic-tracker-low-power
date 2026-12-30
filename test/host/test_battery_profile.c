#include <stdio.h>
#include <string.h>

#include "battery_math.h"
#include "battery_profile.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static int test_common(void)
{
    tracker_battery_profile_t p;

    CHECK(!battery_profile_load(NULL, &p));
    CHECK(!battery_profile_load("bogus", &p));
    CHECK(!battery_profile_load("liion_usb", NULL));

    CHECK(battery_profile_load("none", &p));
    CHECK(!p.enabled);
    CHECK(!p.explicit_wiring);
    CHECK(p.low_batt_recheck_s == 3600);
    CHECK(p.low_batt_recovery_delta_pct == 5);
    CHECK(p.low_batt_confirm_count == 3);
    CHECK(p.low_batt_confirm_delay_s == 60);

    /* Every enabled flavour has a valid 11-point descending table. */
    const char *names[] = {"liion_usb", "liion_solar", "lead_acid_12v", "agm_gel_12v"};
    for (size_t k = 0; k < sizeof(names) / sizeof(names[0]); k++) {
        CHECK(battery_profile_load(names[k], &p));
        CHECK(p.enabled);
        CHECK(p.ocv_points == 11);
        for (uint8_t i = 1; i < p.ocv_points; i++) {
            CHECK(p.ocv_mv[i - 1] > p.ocv_mv[i]);
        }
        CHECK(p.low_batt_confirm_count == 3);
        CHECK(p.low_batt_confirm_delay_s == 60);
        CHECK(p.low_batt_recheck_s == 3600);
        CHECK(!p.low_batt_hard_off);
    }
    return 0;
}

static int test_liion(void)
{
    tracker_battery_profile_t usb;
    tracker_battery_profile_t solar;

    CHECK(battery_profile_load("liion_usb", &usb));
    CHECK(battery_profile_load("liion_solar", &solar));

    CHECK(!usb.explicit_wiring);
    CHECK(usb.gpio == 1 && usb.adc_channel == 0);
    CHECK(usb.ctrl_gpio == 37 && usb.ctrl_active_high);
    CHECK(usb.adc_atten_db == 2.5f);
    CHECK(usb.adc_multiplier > 5.12f && usb.adc_multiplier < 5.13f);
    CHECK(usb.ocv_mv[0] == 4190 && usb.ocv_mv[10] == 3100);
    CHECK(usb.charging_enter_mv == 0 && usb.charging_exit_mv == 0);
    CHECK(usb.absent_mv == 2600);
    CHECK(usb.low_batt_pct == 0);

    CHECK(solar.gpio == 1 && solar.adc_channel == 0);
    CHECK(solar.ctrl_gpio == 37 && solar.ctrl_active_high);
    CHECK(solar.adc_multiplier == usb.adc_multiplier);
    CHECK(memcmp(solar.ocv_mv, usb.ocv_mv, sizeof(usb.ocv_mv)) == 0);
    CHECK(solar.charging_enter_mv == 0 && solar.charging_exit_mv == 0);
    CHECK(solar.absent_mv == 0);
    CHECK(solar.low_batt_pct == 0);

    uint16_t cutoff = 0;
    uint16_t recovery = 0;
    CHECK(battery_ocv_mv_for_pct(usb.low_batt_pct, usb.ocv_mv, usb.ocv_points, &cutoff));
    CHECK(battery_ocv_mv_for_pct((uint8_t)(usb.low_batt_pct + usb.low_batt_recovery_delta_pct),
                                 usb.ocv_mv, usb.ocv_points, &recovery));
    CHECK(cutoff == 3100);
    CHECK(recovery == 3200);
    return 0;
}

static int test_lead_acid(void)
{
    static const uint16_t flooded[11] = {
        12650, 12570, 12490, 12410, 12320, 12240, 12170, 12100, 12020, 11960, 11890,
    };
    static const uint16_t agm[11] = {
        12850, 12750, 12650, 12540, 12420, 12300, 12180, 12060, 11960, 11880, 11800,
    };
    tracker_battery_profile_t p;

    CHECK(battery_profile_load("lead_acid_12v", &p));
    CHECK(p.explicit_wiring);
    CHECK(p.gpio == 6 && p.adc_channel == 5 && p.ctrl_gpio == -1);
    CHECK(p.adc_atten_db == 2.5f);
    CHECK(p.adc_multiplier > 16.43f && p.adc_multiplier < 16.45f);
    CHECK(memcmp(p.ocv_mv, flooded, sizeof(flooded)) == 0);
    CHECK(p.charging_enter_mv == 13000 && p.charging_exit_mv == 12800);
    CHECK(p.absent_mv == 6000);
    CHECK(p.low_batt_pct == 10);
    CHECK(p.low_batt_recovery_delta_pct == 10);
    uint16_t cutoff = 0;
    uint16_t recovery = 0;
    CHECK(battery_ocv_mv_for_pct(p.low_batt_pct, p.ocv_mv, p.ocv_points, &cutoff));
    CHECK(battery_ocv_mv_for_pct((uint8_t)(p.low_batt_pct + p.low_batt_recovery_delta_pct),
                                 p.ocv_mv, p.ocv_points, &recovery));
    CHECK(cutoff == 11960);
    CHECK(recovery == 12020);

    CHECK(battery_profile_load("agm_gel_12v", &p));
    CHECK(p.gpio == 6 && p.adc_channel == 5 && p.ctrl_gpio == -1);
    CHECK(p.adc_multiplier > 16.43f && p.adc_multiplier < 16.45f);
    CHECK(memcmp(p.ocv_mv, agm, sizeof(agm)) == 0);
    CHECK(p.charging_enter_mv == 13000 && p.charging_exit_mv == 12800);
    CHECK(p.absent_mv == 6000);
    CHECK(p.low_batt_pct == 10);
    CHECK(p.low_batt_recovery_delta_pct == 10);
    CHECK(battery_ocv_mv_for_pct(p.low_batt_pct, p.ocv_mv, p.ocv_points, &cutoff));
    CHECK(battery_ocv_mv_for_pct((uint8_t)(p.low_batt_pct + p.low_batt_recovery_delta_pct),
                                 p.ocv_mv, p.ocv_points, &recovery));
    CHECK(cutoff == 11880);
    CHECK(recovery == 11960);
    return 0;
}

int main(void)
{
    if (test_common() || test_liion() || test_lead_acid()) {
        return 1;
    }
    printf("battery_profile: all checks passed\n");
    return 0;
}
