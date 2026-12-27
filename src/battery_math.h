#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Battery percent from the 11-point OCV table; >=12650 mV is 100 %, <=11890 mV is 0 %. */
uint8_t battery_percent_ocv(uint16_t mv);

/* Charging latch hysteresis: latches on above enter_mv, clears below exit_mv. */
bool charging_latch_update(bool latched, uint16_t mv, uint16_t enter_mv, uint16_t exit_mv);
