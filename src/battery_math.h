#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Battery percent from a descending OCV table (100 % at ocv_mv[0], 0 % at the last point). */
uint8_t battery_percent_ocv(uint16_t mv, const uint16_t *ocv_mv, uint8_t ocv_points);

/* OCV threshold in mV for a state of charge (0-100 %), piecewise-linear over the same
 * descending table. Returns false for invalid arguments or a non-descending table. */
bool battery_ocv_mv_for_pct(uint8_t pct, const uint16_t *ocv_mv, uint8_t ocv_points,
                            uint16_t *out_mv);

/* Charging latch hysteresis: latches on above enter_mv, clears below exit_mv. */
bool charging_latch_update(bool latched, uint16_t mv, uint16_t enter_mv, uint16_t exit_mv);
