#include "fem_power.h"

#include <stddef.h>

#define FEM_POWER_MIN_DBM (-9)

/* Meshtastic 2.7.26 src/mesh/LoRaFEMInterface.cpp powerConversion(), HELTEC_V4 tables. */
static const uint16_t s_gc1109_tx_gain[] = {
    11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 10, 10, 9, 9, 8, 7,
};
static const uint16_t s_kct8103l_tx_gain[] = {
    13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 12, 12, 11, 11, 10, 9, 8, 7,
};

#define FEM_GC1109_KIND 1
#define FEM_KCT8103L_KIND 2

int8_t fem_power_convert(int fem_kind, int8_t requested_dbm)
{
    const uint16_t *tx_gain = NULL;
    size_t tx_gain_num = 0;

    if (fem_kind == FEM_GC1109_KIND) {
        tx_gain = s_gc1109_tx_gain;
        tx_gain_num = sizeof(s_gc1109_tx_gain) / sizeof(s_gc1109_tx_gain[0]);
    } else if (fem_kind == FEM_KCT8103L_KIND) {
        tx_gain = s_kct8103l_tx_gain;
        tx_gain_num = sizeof(s_kct8103l_tx_gain) / sizeof(s_kct8103l_tx_gain[0]);
    }

    int power = requested_dbm;
    if (tx_gain != NULL) {
        for (size_t radio_dbm = 0; radio_dbm < tx_gain_num; radio_dbm++) {
            if (((int)radio_dbm + (int)tx_gain[radio_dbm] > power) ||
                ((radio_dbm == tx_gain_num - 1) &&
                 ((int)radio_dbm + (int)tx_gain[radio_dbm] <= power))) {
                power -= (int)tx_gain[radio_dbm];
                break;
            }
        }
    }

    /* SX126xInterface.cpp clamps the SX1262 setting to its minimum of -9 dBm. */
    if (power < FEM_POWER_MIN_DBM) {
        power = FEM_POWER_MIN_DBM;
    }
    return (int8_t)power;
}
