#include <stdio.h>
#include <stdint.h>
#include "battery_math.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main(void)
{
    static const uint16_t ocv[11] = {
        12650, 12570, 12490, 12410, 12320, 12240, 12170, 12100, 12020, 11960, 11890,
    };

    /* Exact table points: 100 % down to 0 % in 10 % steps. */
    for (int i = 0; i < 11; i++) {
        CHECK(battery_percent_ocv(ocv[i]) == (uint8_t)((10 - i) * 10));
    }

    /* Clamping. */
    CHECK(battery_percent_ocv(0) == 0);
    CHECK(battery_percent_ocv(11000) == 0);
    CHECK(battery_percent_ocv(11889) == 0);
    CHECK(battery_percent_ocv(11890) == 0);
    CHECK(battery_percent_ocv(12650) == 100);
    CHECK(battery_percent_ocv(12651) == 100);
    CHECK(battery_percent_ocv(14000) == 100);
    CHECK(battery_percent_ocv(UINT16_MAX) == 100);

    /* Interior linear interpolation (integer arithmetic per spec formula). */
    CHECK(battery_percent_ocv(12610) == 95);
    CHECK(battery_percent_ocv(12530) == 85);
    CHECK(battery_percent_ocv(12450) == 75);
    CHECK(battery_percent_ocv(12365) == 65);
    CHECK(battery_percent_ocv(12280) == 55);
    CHECK(battery_percent_ocv(12240) == 50);
    CHECK(battery_percent_ocv(12145) == 36); /* variant formula: 36.43 -> 36 */
    CHECK(battery_percent_ocv(12100) == 30);
    CHECK(battery_percent_ocv(12060) == 25);
    CHECK(battery_percent_ocv(11990) == 15);
    CHECK(battery_percent_ocv(11925) == 5);

    /* Non-integer interior values (complete interpolation, truncated once). */
    CHECK(battery_percent_ocv(12169) == 39);
    CHECK(battery_percent_ocv(12144) == 36);
    CHECK(battery_percent_ocv(12142) == 36);
    CHECK(battery_percent_ocv(12239) == 49);
    CHECK(battery_percent_ocv(12409) == 69);
    CHECK(battery_percent_ocv(11959) == 9);

    /* Charging latch hysteresis: enter > 13200, exit < 13000. */
    CHECK(!charging_latch_update(false, 13200, 13200, 13000)); /* == enter stays */
    CHECK(charging_latch_update(false, 13201, 13200, 13000));  /* > enter latches */
    CHECK(charging_latch_update(true, 13201, 13200, 13000));   /* stays latched */
    CHECK(charging_latch_update(true, 13100, 13200, 13000));   /* between keeps latched */
    CHECK(charging_latch_update(true, 13000, 13200, 13000));   /* == exit stays latched */
    CHECK(!charging_latch_update(true, 12999, 13200, 13000));  /* < exit clears */
    CHECK(!charging_latch_update(false, 12999, 13200, 13000)); /* stays unlatched */
    CHECK(!charging_latch_update(false, 13000, 13200, 13000)); /* == exit unlatched stays */
    CHECK(!charging_latch_update(false, 13100, 13200, 13000)); /* between unlatched stays */
    CHECK(charging_latch_update(true, 13900, 13200, 13000));   /* high stays latched */

    printf("battery_math: all checks passed\n");
    return 0;
}
