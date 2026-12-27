#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Converts the requested output power at the FEM antenna port into the SX1262
 * drive level, using the Meshtastic 2.7.26 Heltec V4 gain tables for GC1109
 * and KCT8103L. fem_kind uses tracker_fem_t values (1 = GC1109, 2 = KCT8103L;
 * anything else returns requested power clamped to -9 dBm minimum). */
int8_t fem_power_convert(int fem_kind, int8_t requested_dbm);

#ifdef __cplusplus
}
#endif
