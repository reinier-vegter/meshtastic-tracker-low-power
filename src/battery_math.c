#include "battery_math.h"
#include <stddef.h>

uint8_t battery_percent_ocv(uint16_t mv, const uint16_t *ocv_mv, uint8_t ocv_points)
{
    if (ocv_mv == NULL || ocv_points < 2) {
        return 0;
    }
    if (mv >= ocv_mv[0]) {
        return 100;
    }
    if (mv <= ocv_mv[ocv_points - 1]) {
        return 0;
    }

    /* Same interpolation as Meshtastic 2.7.26 Power.cpp: compute the full
     * percentage, then truncate once (not the per-segment drop). */
    for (uint32_t i = 1; i < ocv_points; i++) {
        if (mv >= ocv_mv[i]) {
            const double soc = (100.0 / (double)(ocv_points - 1)) *
                ((double)(ocv_points - 1 - i) +
                 (double)(mv - ocv_mv[i]) /
                     (double)(ocv_mv[i - 1] - ocv_mv[i]));
            if (soc <= 0.0) {
                return 0;
            }
            if (soc >= 100.0) {
                return 100;
            }
            return (uint8_t)soc;
        }
    }
    return 0;
}

bool charging_latch_update(bool latched, uint16_t mv, uint16_t enter_mv, uint16_t exit_mv)
{
    if (latched) {
        return mv >= exit_mv;
    }
    return mv > enter_mv;
}
