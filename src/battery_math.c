#include "battery_math.h"

/* Heltec V4 12 V variant OCV table (55 Ah lead-acid), 100 % down to 0 % in 10 % steps. */
static const uint16_t s_ocv_mv[] = {
    12650, 12570, 12490, 12410, 12320, 12240, 12170, 12100, 12020, 11960, 11890,
};

#define OCV_POINTS (sizeof(s_ocv_mv) / sizeof(s_ocv_mv[0]))

uint8_t battery_percent_ocv(uint16_t mv)
{
    if (mv >= s_ocv_mv[0]) {
        return 100;
    }
    if (mv <= s_ocv_mv[OCV_POINTS - 1]) {
        return 0;
    }

    /* Same interpolation as Meshtastic 2.7.26 Power.cpp: compute the full
     * percentage, then truncate once (not the per-segment drop). */
    for (uint32_t i = 1; i < OCV_POINTS; i++) {
        if (mv >= s_ocv_mv[i]) {
            const double soc = (100.0 / (double)(OCV_POINTS - 1)) *
                ((double)(OCV_POINTS - 1 - i) +
                 (double)(mv - s_ocv_mv[i]) /
                     (double)(s_ocv_mv[i - 1] - s_ocv_mv[i]));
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
