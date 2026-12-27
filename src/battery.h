#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    bool valid;
    uint16_t mv;
    uint8_t percent;
} tracker_battery_t;

/* Configures ADC1 oneshot for GPIO6 / ADC1_CH5 with curve-fitting calibration. */
void battery_init(void);

/* Averages 15 samples, scales by the 16.44 multiplier and computes OCV percent.
 * Returns an error (valid = false) on ADC failure without fabricating values. */
esp_err_t battery_measure(tracker_battery_t *out);
