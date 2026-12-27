#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config.h"
#include "esp_err.h"

typedef struct {
    bool valid;
    uint16_t mv;
    uint8_t percent;
} tracker_battery_t;

/* Configures ADC1 oneshot for the configured battery channel with curve-fitting calibration. */
void battery_init(const tracker_config_t *cfg);

/* Averages 15 samples, scales by the configured multiplier and computes OCV percent
 * from the configured OCV table. Returns an error (valid = false) on ADC failure. */
esp_err_t battery_measure(const tracker_config_t *cfg, tracker_battery_t *out);
