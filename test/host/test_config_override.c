#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "config.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

/* Compiled against test/host/config_override_fixture/tracker_local.h:
 * lead_acid_12v profile plus every override macro. */
int main(void)
{
    tracker_config_t cfg;
    CHECK(config_load(&cfg) == ESP_OK);
    CHECK(config_is_valid(&cfg));

    CHECK(cfg.battery_enabled);
    CHECK(cfg.battery_gpio == 7);
    CHECK(cfg.battery_adc_channel == 6);
    CHECK(cfg.battery_ctrl_gpio == 12);
    CHECK(!cfg.battery_ctrl_active_high);
    CHECK(cfg.battery_adc_atten_db == 6.0f);
    CHECK(cfg.battery_adc_multiplier > 17.49f && cfg.battery_adc_multiplier < 17.51f);

    /* Custom OCV overrides the profile table and drives the thresholds. */
    CHECK(cfg.ocv_points == 2);
    CHECK(cfg.ocv_mv[0] == 13000 && cfg.ocv_mv[1] == 11000);
    CHECK(cfg.battery_low_batt_pct == 10);
    CHECK(cfg.low_batt_mv == 11200);
    CHECK(cfg.low_batt_recovery_mv == 11400);

    CHECK(cfg.battery_charging_detect);
    CHECK(cfg.charging_enter_mv == 12000);
    CHECK(cfg.charging_exit_mv == 11700);
    CHECK(cfg.battery_absent_mv == 10000);
    CHECK(cfg.low_batt_hard_off);
    CHECK(cfg.low_batt_recheck_s == 1200);
    CHECK(cfg.low_batt_confirm_count == 2);
    CHECK(cfg.low_batt_confirm_delay_s == 30);

    /* Both GNSS strategies are parsed independently. */
    CHECK(cfg.gnss_strategy_fast == TRACKER_GNSS_POWER_DOWN);
    CHECK(cfg.gnss_strategy_slow == TRACKER_GNSS_STANDBY);

    printf("config_override: all checks passed\n");
    return 0;
}
