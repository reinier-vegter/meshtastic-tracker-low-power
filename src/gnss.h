#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "config.h"

typedef struct {
    bool valid;
    int32_t lat_e7;
    int32_t lon_e7;
    int32_t alt_m;
    uint32_t epoch_s;
    uint8_t sats;
    uint16_t hdop_centi;
    uint16_t pdop_centi;
    uint16_t vdop_centi;
} tracker_fix_t;

/* Configures GNSS power/control pins and UART1 (9600, TX38/RX39), releases deep-sleep holds
 * and prepares the L76K according to cfg->gnss_strategy. */
void gnss_init(const tracker_config_t *cfg);

/* Waits up to timeout_ms for a valid GGA/RMC fix; fills *fix and returns true on success. */
bool gnss_acquire_fix(tracker_fix_t *fix, uint32_t timeout_ms);

/* Places the L76K in standby (strategy standby) or powers it down, and holds pins for deep sleep. */
void gnss_sleep(const tracker_config_t *cfg);

/* Forces VGNSS off and holds safe levels (used for permanent low-battery sleep, even before gnss_init). */
void gnss_power_off(void);
