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
    static const uint16_t ocv12v[11] = {
        12650, 12570, 12490, 12410, 12320, 12240, 12170, 12100, 12020, 11960, 11890,
    };
    static const uint16_t ocv_lipo[11] = {
        4190, 4050, 3990, 3890, 3800, 3720, 3630, 3530, 3420, 3300, 3100,
    };

    /* Exact table points: 100 % down to 0 % in 10 % steps. */
    for (int i = 0; i < 11; i++) {
        CHECK(battery_percent_ocv(ocv12v[i], ocv12v, 11) == (uint8_t)((10 - i) * 10));
        CHECK(battery_percent_ocv(ocv_lipo[i], ocv_lipo, 11) == (uint8_t)((10 - i) * 10));
    }

    /* Clamping. */
    CHECK(battery_percent_ocv(0, ocv12v, 11) == 0);
    CHECK(battery_percent_ocv(11000, ocv12v, 11) == 0);
    CHECK(battery_percent_ocv(11889, ocv12v, 11) == 0);
    CHECK(battery_percent_ocv(11890, ocv12v, 11) == 0);
    CHECK(battery_percent_ocv(12650, ocv12v, 11) == 100);
    CHECK(battery_percent_ocv(12651, ocv12v, 11) == 100);
    CHECK(battery_percent_ocv(14000, ocv12v, 11) == 100);
    CHECK(battery_percent_ocv(UINT16_MAX, ocv12v, 11) == 100);
    CHECK(battery_percent_ocv(3099, ocv_lipo, 11) == 0);
    CHECK(battery_percent_ocv(3100, ocv_lipo, 11) == 0);
    CHECK(battery_percent_ocv(4190, ocv_lipo, 11) == 100);

    /* Interior linear interpolation (integer arithmetic per spec formula). */
    CHECK(battery_percent_ocv(12610, ocv12v, 11) == 95);
    CHECK(battery_percent_ocv(12530, ocv12v, 11) == 85);
    CHECK(battery_percent_ocv(12450, ocv12v, 11) == 75);
    CHECK(battery_percent_ocv(12365, ocv12v, 11) == 65);
    CHECK(battery_percent_ocv(12280, ocv12v, 11) == 55);
    CHECK(battery_percent_ocv(12240, ocv12v, 11) == 50);
    CHECK(battery_percent_ocv(12145, ocv12v, 11) == 36); /* variant formula: 36.43 -> 36 */
    CHECK(battery_percent_ocv(12100, ocv12v, 11) == 30);
    CHECK(battery_percent_ocv(12060, ocv12v, 11) == 25);
    CHECK(battery_percent_ocv(11990, ocv12v, 11) == 15);
    CHECK(battery_percent_ocv(11925, ocv12v, 11) == 5);

    /* LiPo default table: 4120 mV is halfway between 4190 and 4050 -> 95 %. */
    CHECK(battery_percent_ocv(4120, ocv_lipo, 11) == 95);
    CHECK(battery_percent_ocv(3800, ocv_lipo, 11) == 60);
    CHECK(battery_percent_ocv(3300, ocv_lipo, 11) == 10);

    /* Non-integer interior values (complete interpolation, truncated once). */
    CHECK(battery_percent_ocv(12169, ocv12v, 11) == 39);
    CHECK(battery_percent_ocv(12144, ocv12v, 11) == 36);
    CHECK(battery_percent_ocv(12142, ocv12v, 11) == 36);
    CHECK(battery_percent_ocv(12239, ocv12v, 11) == 49);
    CHECK(battery_percent_ocv(12409, ocv12v, 11) == 69);
    CHECK(battery_percent_ocv(11959, ocv12v, 11) == 9);

    /* Invalid table arguments. */
    CHECK(battery_percent_ocv(4000, NULL, 11) == 0);
    CHECK(battery_percent_ocv(4000, ocv_lipo, 1) == 0);

    /* OCV threshold for a percentage (used for low-battery cutoff/recovery). */
    static const uint16_t ocv_agm[11] = {
        12850, 12750, 12650, 12540, 12420, 12300, 12180, 12060, 11960, 11880, 11800,
    };
    uint16_t mv = 0;
    CHECK(battery_ocv_mv_for_pct(100, ocv12v, 11, &mv) && mv == 12650);
    CHECK(battery_ocv_mv_for_pct(0, ocv12v, 11, &mv) && mv == 11890);
    CHECK(battery_ocv_mv_for_pct(10, ocv12v, 11, &mv) && mv == 11960);
    CHECK(battery_ocv_mv_for_pct(20, ocv12v, 11, &mv) && mv == 12020);
    CHECK(battery_ocv_mv_for_pct(5, ocv_lipo, 11, &mv) && mv == 3200);
    CHECK(battery_ocv_mv_for_pct(0, ocv_lipo, 11, &mv) && mv == 3100);
    CHECK(battery_ocv_mv_for_pct(10, ocv_agm, 11, &mv) && mv == 11880);
    CHECK(battery_ocv_mv_for_pct(20, ocv_agm, 11, &mv) && mv == 11960);

    /* Two-point custom table. */
    static const uint16_t ocv_two[2] = {4000, 3000};
    CHECK(battery_ocv_mv_for_pct(100, ocv_two, 2, &mv) && mv == 4000);
    CHECK(battery_ocv_mv_for_pct(0, ocv_two, 2, &mv) && mv == 3000);
    CHECK(battery_ocv_mv_for_pct(50, ocv_two, 2, &mv) && mv == 3500);
    CHECK(battery_ocv_mv_for_pct(25, ocv_two, 2, &mv) && mv == 3250);
    CHECK(battery_ocv_mv_for_pct(75, ocv_two, 2, &mv) && mv == 3750);

    static const uint16_t ocv_bad[2] = {3000, 3100};
    CHECK(!battery_ocv_mv_for_pct(50, ocv_bad, 2, &mv));
    CHECK(!battery_ocv_mv_for_pct(50, ocv_two, 2, NULL));
    CHECK(!battery_ocv_mv_for_pct(50, NULL, 2, &mv));
    CHECK(!battery_ocv_mv_for_pct(50, ocv_two, 1, &mv));
    CHECK(!battery_ocv_mv_for_pct(101, ocv_two, 2, &mv));

    /* Charging latch hysteresis: enter > 13000, exit < 12800. */
    CHECK(!charging_latch_update(false, 13000, 13000, 12800)); /* == enter stays */
    CHECK(charging_latch_update(false, 13001, 13000, 12800));  /* > enter latches */
    CHECK(charging_latch_update(true, 13001, 13000, 12800));   /* stays latched */
    CHECK(charging_latch_update(true, 12900, 13000, 12800));   /* between keeps latched */
    CHECK(charging_latch_update(true, 12800, 13000, 12800));   /* == exit stays latched */
    CHECK(!charging_latch_update(true, 12799, 13000, 12800));  /* < exit clears */
    CHECK(!charging_latch_update(false, 12799, 13000, 12800)); /* stays unlatched */
    CHECK(!charging_latch_update(false, 12800, 13000, 12800)); /* == exit unlatched stays */
    CHECK(!charging_latch_update(false, 12900, 13000, 12800)); /* between unlatched stays */
    CHECK(charging_latch_update(true, 13700, 13000, 12800));   /* high stays latched */

    printf("battery_math: all checks passed\n");
    return 0;
}
