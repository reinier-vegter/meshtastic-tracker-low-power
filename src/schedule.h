#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Great-circle distance in metres between two 1e-7 degree coordinates. */
uint32_t schedule_distance_m(int32_t lat1_e7, int32_t lon1_e7, int32_t lat2_e7, int32_t lon2_e7);

/* True when distance exceeds threshold_m. */
bool schedule_moved(int32_t last_lat_e7, int32_t last_lon_e7,
                    int32_t lat_e7, int32_t lon_e7, uint32_t threshold_m);

/* 300 s fast interval while charging or moved; otherwise default interval. */
uint32_t schedule_interval_s(uint32_t interval_default_s, uint32_t interval_fast_s,
                             bool charging, bool moved);

typedef enum {
    TRACKER_LOW_BATT_NONE = 0,
    TRACKER_LOW_BATT_CONFIRM,
    TRACKER_LOW_BATT_PERMANENT,
} tracker_low_batt_action_t;

/* Advances the consecutive-low-sample counter.
 * mv >= cutoff_mv resets *count to 0 and returns NONE.
 * Otherwise increments *count; <= confirm_count returns CONFIRM, above returns PERMANENT. */
tracker_low_batt_action_t schedule_low_batt_step(uint16_t mv, uint16_t cutoff_mv,
                                                 uint8_t confirm_count, uint8_t *count);

/* Reserved low_batt_count value marking confirmed-low recovery hibernation. */
#define TRACKER_LOW_BATT_HIBERNATE UINT8_MAX

typedef enum {
    TRACKER_LOW_BATT_HIBERNATE_NOT_SET = 0,
    TRACKER_LOW_BATT_HIBERNATE_STAY,
    TRACKER_LOW_BATT_HIBERNATE_RECOVER,
} tracker_low_batt_hibernate_action_t;

bool schedule_low_batt_is_hibernating(uint8_t count);
void schedule_low_batt_set_hibernating(uint8_t *count);

/* While hibernating, mv >= recovery_mv clears *count (to 0) and returns RECOVER;
 * any lower valid sample keeps the marker and returns STAY. */
tracker_low_batt_hibernate_action_t schedule_low_batt_hibernate_step(
    uint16_t mv, uint16_t recovery_mv, uint8_t *count);
