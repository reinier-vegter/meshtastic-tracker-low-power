#include "schedule.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

/* Reference haversine distance using the same earth radius. */
static double ref_distance_m(double lat1, double lon1, double lat2, double lon2)
{
    const double rad = 3.14159265358979323846 / 180.0;
    const double la1 = lat1 * rad, lo1 = lon1 * rad;
    const double la2 = lat2 * rad, lo2 = lon2 * rad;
    const double dlat = la2 - la1, dlon = lo2 - lo1;
    const double a = sin(dlat / 2) * sin(dlat / 2) +
                     cos(la1) * cos(la2) * sin(dlon / 2) * sin(dlon / 2);
    return 2.0 * 6371000.0 * asin(sqrt(a));
}

static int test_distance(void)
{
    CHECK(schedule_distance_m(400000000, -740000000, 400000000, -740000000) == 0);

    /* ~100 m north: 1e-7 deg lat is about 0.0111 m; 100 m ~= 8993e-7 deg */
    uint32_t d100 = schedule_distance_m(400000000, -740000000, 400008993, -740000000);
    double ref100 = ref_distance_m(40.0, -74.0, 40.0008993, -74.0);
    CHECK(fabs((double)d100 - ref100) <= 2.0);
    CHECK(d100 >= 98 && d100 <= 102);

    /* 0.001 deg latitude ~= 111.2 m */
    uint32_t d111 = schedule_distance_m(0, 0, 10000, 0);
    CHECK(d111 >= 110 && d111 <= 113);

    /* East-west at lat 60 is about half the equatorial longitude distance */
    uint32_t east_eq = schedule_distance_m(0, 0, 0, 10000);
    uint32_t east_60 = schedule_distance_m(600000000, 0, 600000000, 10000);
    CHECK(east_60 >= 54 && east_60 <= 57);
    CHECK(east_60 * 2 >= east_eq - 3 && east_60 * 2 <= east_eq + 3);

    /* Boundary: strict > threshold */
    int32_t lat2 = 400008993;
    uint32_t d = schedule_distance_m(400000000, -740000000, lat2, -740000000);
    CHECK(d > 0);
    CHECK(!schedule_moved(400000000, -740000000, lat2, -740000000, d));
    CHECK(schedule_moved(400000000, -740000000, lat2, -740000000, d - 1));

    /* threshold 0: identical false, nonzero true */
    CHECK(!schedule_moved(100, 200, 100, 200, 0));
    CHECK(schedule_moved(100, 200, 100 + 10000, 200, 0));
    return 0;
}

static int test_interval(void)
{
    CHECK(schedule_interval_s(900, 300, false, false) == 900);
    CHECK(schedule_interval_s(900, 300, true, false) == 300);
    CHECK(schedule_interval_s(900, 300, false, true) == 300);
    CHECK(schedule_interval_s(900, 300, true, true) == 300);
    return 0;
}

static int test_fast_hold(void)
{
    uint32_t until = 0;

    /* Cold start: no previous activity means no hold. */
    CHECK(!schedule_fast_hold_update(false, false, 0, &until));
    CHECK(until == 0);

    /* Movement refreshes the deadline; the current sample itself is fast. */
    CHECK(!schedule_fast_hold_update(false, true, 900, &until));
    CHECK(until == 900 + SCHEDULE_FAST_HOLD_S);

    /* A failed fix or sub-threshold cycle keeps fast mode through the deadline. */
    bool hold = schedule_fast_hold_update(false, false, 1200, &until);
    CHECK(hold);
    CHECK(schedule_interval_s(900, 300, false, hold) == 300);
    CHECK(schedule_fast_hold_update(false, false, 900 + SCHEDULE_FAST_HOLD_S - 1, &until));

    /* Exact deadline and beyond fall back to the default interval. */
    CHECK(!schedule_fast_hold_update(false, false, 900 + SCHEDULE_FAST_HOLD_S, &until));
    CHECK(!schedule_fast_hold_update(false, false, 900 + SCHEDULE_FAST_HOLD_S + 300, &until));

    /* Charging also refreshes the deadline. */
    CHECK(!schedule_fast_hold_update(true, false, 5000, &until));
    CHECK(until == 5000 + SCHEDULE_FAST_HOLD_S);
    CHECK(schedule_fast_hold_update(false, false, 5100, &until));

    /* Fresh movement refreshes an already active hold. */
    CHECK(!schedule_fast_hold_update(false, true, 5200, &until));
    CHECK(until == 5200 + SCHEDULE_FAST_HOLD_S);
    CHECK(schedule_fast_hold_update(false, false, until - 1, &until));

    /* Deadline comparison survives uptime wraparound. */
    until = 0;
    const uint32_t start = UINT32_MAX - 100;
    CHECK(!schedule_fast_hold_update(false, true, start, &until));
    CHECK(until == start + SCHEDULE_FAST_HOLD_S);
    CHECK(schedule_fast_hold_update(false, false, 200, &until));
    CHECK(!schedule_fast_hold_update(false, false, until, &until));

    /* NULL deadline reports no hold instead of crashing. */
    CHECK(!schedule_fast_hold_update(false, false, 0, NULL));
    CHECK(!schedule_fast_hold_update(false, true, 100, NULL));
    return 0;
}

static int test_low_batt(void)
{
    uint8_t count = 0;
    const uint16_t cutoff = 11890;

    /* confirm_count 3: 3 CONFIRM then PERMANENT on 4th low */
    CHECK(schedule_low_batt_step(11889, cutoff, 3, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(count == 1);
    CHECK(schedule_low_batt_step(11000, cutoff, 3, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(count == 2);
    CHECK(schedule_low_batt_step(11200, cutoff, 3, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(count == 3);
    CHECK(schedule_low_batt_step(11000, cutoff, 3, &count) == TRACKER_LOW_BATT_PERMANENT);
    CHECK(count == 4);

    /* Recovery after 1 low resets counter */
    count = 0;
    CHECK(schedule_low_batt_step(11000, cutoff, 3, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(schedule_low_batt_step(11890, cutoff, 3, &count) == TRACKER_LOW_BATT_NONE);
    CHECK(count == 0);
    CHECK(schedule_low_batt_step(11000, cutoff, 3, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(count == 1);

    /* Recovery after 3 lows resets counter */
    count = 0;
    for (int i = 0; i < 3; i++) {
        CHECK(schedule_low_batt_step(11000, cutoff, 3, &count) == TRACKER_LOW_BATT_CONFIRM);
    }
    CHECK(count == 3);
    CHECK(schedule_low_batt_step(12000, cutoff, 3, &count) == TRACKER_LOW_BATT_NONE);
    CHECK(count == 0);

    /* confirm_count 0: first low -> PERMANENT */
    count = 0;
    CHECK(schedule_low_batt_step(11889, cutoff, 0, &count) == TRACKER_LOW_BATT_PERMANENT);
    CHECK(count == 1);
    CHECK(schedule_low_batt_step(11890, cutoff, 0, &count) == TRACKER_LOW_BATT_NONE);
    CHECK(count == 0);

    /* mv == cutoff boundary is not low */
    count = 5;
    CHECK(schedule_low_batt_step(11890, cutoff, 3, &count) == TRACKER_LOW_BATT_NONE);
    CHECK(count == 0);

    /* Saturation at 255 */
    count = 250;
    CHECK(schedule_low_batt_step(11000, cutoff, 255, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(count == 251);
    count = 255;
    CHECK(schedule_low_batt_step(11000, cutoff, 3, &count) == TRACKER_LOW_BATT_PERMANENT);
    CHECK(count == 255);
    /* Saturation with confirm_count 255 stays CONFIRM, never wraps */
    count = 254;
    CHECK(schedule_low_batt_step(11000, cutoff, 255, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(count == 255);
    CHECK(schedule_low_batt_step(11000, cutoff, 255, &count) == TRACKER_LOW_BATT_CONFIRM);
    CHECK(count == 255);

    /* NULL count does not crash */
    CHECK(schedule_low_batt_step(11000, cutoff, 3, NULL) == TRACKER_LOW_BATT_PERMANENT);
    CHECK(schedule_low_batt_step(11890, cutoff, 3, NULL) == TRACKER_LOW_BATT_NONE);

    return 0;
}

static int test_low_batt_hibernate(void)
{
    const uint16_t cutoff = 12060;
    const uint16_t recovery = 12100;
    uint8_t count = 0;

    /* Ordinary confirmation sequence: 3 confirmations, then the 4th low
     * sample is the transition point the firmware turns into hibernation. */
    for (int i = 0; i < 3; i++) {
        CHECK(schedule_low_batt_step(12000, cutoff, 3, &count) == TRACKER_LOW_BATT_CONFIRM);
        CHECK(count == (uint8_t)(i + 1));
    }
    CHECK(schedule_low_batt_step(12000, cutoff, 3, &count) == TRACKER_LOW_BATT_PERMANENT);
    CHECK(count == 4);
    CHECK(!schedule_low_batt_is_hibernating(count));

    /* HARD_OFF=0: firmware marks hibernation instead of permanent sleep. */
    schedule_low_batt_set_hibernating(&count);
    CHECK(count == TRACKER_LOW_BATT_HIBERNATE);
    CHECK(schedule_low_batt_is_hibernating(count));

    /* Below cutoff stays hibernating. */
    CHECK(schedule_low_batt_hibernate_step(11500, recovery, &count) ==
          TRACKER_LOW_BATT_HIBERNATE_STAY);
    CHECK(count == TRACKER_LOW_BATT_HIBERNATE);

    /* Between cutoff and recovery still hibernates (hysteresis). */
    CHECK(schedule_low_batt_hibernate_step(cutoff, recovery, &count) ==
          TRACKER_LOW_BATT_HIBERNATE_STAY);
    CHECK(schedule_low_batt_hibernate_step(recovery - 1, recovery, &count) ==
          TRACKER_LOW_BATT_HIBERNATE_STAY);
    CHECK(count == TRACKER_LOW_BATT_HIBERNATE);

    /* Exact recovery threshold (>=) clears the marker. */
    CHECK(schedule_low_batt_hibernate_step(recovery, recovery, &count) ==
          TRACKER_LOW_BATT_HIBERNATE_RECOVER);
    CHECK(count == 0);
    CHECK(!schedule_low_batt_is_hibernating(count));

    /* Above recovery also recovers. */
    schedule_low_batt_set_hibernating(&count);
    CHECK(schedule_low_batt_hibernate_step(12500, recovery, &count) ==
          TRACKER_LOW_BATT_HIBERNATE_RECOVER);
    CHECK(count == 0);

    /* Step without marker reports NOT_SET and leaves the counter alone. */
    count = 2;
    CHECK(schedule_low_batt_hibernate_step(13000, recovery, &count) ==
          TRACKER_LOW_BATT_HIBERNATE_NOT_SET);
    CHECK(count == 2);
    CHECK(schedule_low_batt_hibernate_step(13000, recovery, NULL) ==
          TRACKER_LOW_BATT_HIBERNATE_NOT_SET);
    schedule_low_batt_set_hibernating(NULL);

    /* Absent/PC-debug override simply clears the counter. */
    schedule_low_batt_set_hibernating(&count);
    count = 0;
    CHECK(!schedule_low_batt_is_hibernating(count));
    return 0;
}

int main(void)
{
    if (test_distance() || test_interval() || test_fast_hold() || test_low_batt() ||
        test_low_batt_hibernate()) {
        return 1;
    }
    printf("test_schedule: PASS\n");
    return 0;
}
