#pragma once

#include <stddef.h>
#include <stdint.h>
#include "config.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Initializes SX1262 through RadioLib, detects/initializes the FEM and prepares for TX. */
esp_err_t radio_init(const tracker_config_t *cfg);

/* Sends one LoRa packet (explicit header, CRC on) and returns to standby. */
esp_err_t radio_tx(const uint8_t *data, size_t len);

/* Puts the SX1262 and FEM into low-power sleep and leaves safe GPIO states. */
void radio_sleep(void);

/* FEM detected/enabled at last init (GC1109 or KCT8103L). */
tracker_fem_t radio_detected_fem(void);

#ifdef __cplusplus
}
#endif
