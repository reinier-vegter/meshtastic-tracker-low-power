#include "schedule.h"

#include <math.h>
#include <stddef.h>

#define EARTH_RADIUS_M 6371000.0
#define DEG_TO_RAD (3.14159265358979323846 / 180.0)

uint32_t schedule_distance_m(int32_t lat1_e7, int32_t lon1_e7, int32_t lat2_e7, int32_t lon2_e7)
{
    if (lat1_e7 == lat2_e7 && lon1_e7 == lon2_e7) {
        return 0;
    }

    const double lat1 = (double)lat1_e7 / 1e7 * DEG_TO_RAD;
    const double lon1 = (double)lon1_e7 / 1e7 * DEG_TO_RAD;
    const double lat2 = (double)lat2_e7 / 1e7 * DEG_TO_RAD;
    const double lon2 = (double)lon2_e7 / 1e7 * DEG_TO_RAD;

    const double dlat = lat2 - lat1;
    const double dlon = lon2 - lon1;
    const double s_lat = sin(dlat / 2.0);
    const double s_lon = sin(dlon / 2.0);
    double a = s_lat * s_lat + cos(lat1) * cos(lat2) * s_lon * s_lon;
    if (a > 1.0) {
        a = 1.0;
    }
    const double d = 2.0 * EARTH_RADIUS_M * asin(sqrt(a));
    return (uint32_t)(d + 0.5);
}

bool schedule_moved(int32_t last_lat_e7, int32_t last_lon_e7,
                    int32_t lat_e7, int32_t lon_e7, uint32_t threshold_m)
{
    return schedule_distance_m(last_lat_e7, last_lon_e7, lat_e7, lon_e7) > threshold_m;
}

uint32_t schedule_interval_s(uint32_t interval_default_s, uint32_t interval_fast_s,
                             bool charging, bool moved)
{
    return (charging || moved) ? interval_fast_s : interval_default_s;
}

bool schedule_fast_hold_update(bool charging, bool moved, uint32_t uptime_s,
                               uint32_t *hold_until_s)
{
    if (charging || moved) {
        if (hold_until_s != NULL) {
            *hold_until_s = uptime_s + SCHEDULE_FAST_HOLD_S;
        }
        return false;
    }
    if (hold_until_s == NULL) {
        return false;
    }
    return (int32_t)(*hold_until_s - uptime_s) > 0;
}

tracker_low_batt_action_t schedule_low_batt_step(uint16_t mv, uint16_t cutoff_mv,
                                                 uint8_t confirm_count, uint8_t *count)
{
    if (count == NULL) {
        return (mv < cutoff_mv) ? TRACKER_LOW_BATT_PERMANENT : TRACKER_LOW_BATT_NONE;
    }

    if (mv >= cutoff_mv) {
        *count = 0;
        return TRACKER_LOW_BATT_NONE;
    }

    if (*count < 255) {
        (*count)++;
    }
    return (*count <= confirm_count) ? TRACKER_LOW_BATT_CONFIRM : TRACKER_LOW_BATT_PERMANENT;
}

bool schedule_low_batt_is_hibernating(uint8_t count)
{
    return count == TRACKER_LOW_BATT_HIBERNATE;
}

void schedule_low_batt_set_hibernating(uint8_t *count)
{
    if (count != NULL) {
        *count = TRACKER_LOW_BATT_HIBERNATE;
    }
}

tracker_low_batt_hibernate_action_t schedule_low_batt_hibernate_step(
    uint16_t mv, uint16_t recovery_mv, uint8_t *count)
{
    if (count == NULL || *count != TRACKER_LOW_BATT_HIBERNATE) {
        return TRACKER_LOW_BATT_HIBERNATE_NOT_SET;
    }
    if (mv >= recovery_mv) {
        *count = 0;
        return TRACKER_LOW_BATT_HIBERNATE_RECOVER;
    }
    return TRACKER_LOW_BATT_HIBERNATE_STAY;
}
