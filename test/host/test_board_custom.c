#include <math.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "config.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main(void)
{
    const tracker_board_t *b = board_current();
    CHECK(b != NULL);
    CHECK(strcmp(b->id, "t_beam_1w") == 0);
    CHECK(b->battery.has_custom_ocv);
    CHECK(b->battery.ocv_mv[0] == 7950 && b->battery.ocv_mv[10] == 6000);
    CHECK(b->battery.absent_mv == 5500);
    CHECK(b->gnss.enable_pin == 16 && b->gnss.enable_active_high);
    CHECK(b->rails.sx_power_en == 40);

    tracker_config_t cfg;
    CHECK(config_load(&cfg) == ESP_OK);
    CHECK(config_is_valid(&cfg));
    CHECK(cfg.battery_enabled);
    CHECK(cfg.battery_gpio == 4);
    CHECK(cfg.battery_adc_unit == 0);
    CHECK(cfg.battery_adc_channel == 3); /* ESP32-S3 ADC1 GPIO4 -> channel 3 */
    CHECK(cfg.battery_ctrl_gpio == -1);
    CHECK(!cfg.battery_ctrl_pullup);
    CHECK(fabsf(cfg.battery_adc_atten_db - 12.0f) < 0.001f);
    CHECK(fabsf(cfg.battery_adc_multiplier - 2.9333f) < 0.001f);
    CHECK(cfg.ocv_points == 11);
    CHECK(cfg.ocv_mv[0] == 7950 && cfg.ocv_mv[10] == 6000);
    CHECK(cfg.battery_absent_mv == 5500);
    CHECK(cfg.low_batt_mv == 6000);
    CHECK(cfg.low_batt_recovery_mv > cfg.low_batt_mv);
    CHECK(cfg.charging_enter_mv == 0 && cfg.charging_exit_mv == 0);

    printf("board_custom_config: all checks passed\n");
    return 0;
}
