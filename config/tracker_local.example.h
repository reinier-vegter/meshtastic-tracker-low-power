#pragma once

/*
 * Low-power Meshtastic GPS tracker configuration template (compiled into the firmware, not stored
 * in NVS). Copy to the gitignored config/tracker_local.h, fill in channel
 * name/PSK and node identity, then rebuild and flash/OTA.
 */

/* Meshtastic channel: name and LoRa settings must match the receiving node.
 * PSK may be hex (2/32/64 digits) or Meshtastic base64 (1/16/32 bytes).
 * Spanish community custom preset (Personalizado): EU_868, BW 62.5 kHz
 * (Meshtastic "62 kHz"), SF 7, CR 5, 869.618 MHz, hop limit 3.
 * Sync word 0x2B and preamble 16 are the Meshtastic defaults. */
#define TRACKER_CHANNEL_PSK ""
#define TRACKER_CHANNEL_NAME "changeme"
#define TRACKER_LORA_REGION "EU_868"   /* provisioning/regulatory label only */
#define TRACKER_FREQ_KHZ 869618        /* 869.618 MHz; SX1262 steps ~61 Hz */
#define TRACKER_BW_KHZ 62.5f           /* Meshtastic 62 kHz code -> 62.5 kHz */
#define TRACKER_SF 7
#define TRACKER_CR 5
#define TRACKER_SYNC_WORD 0x2B
#define TRACKER_PREAMBLE 16
#define TRACKER_TX_POWER_DBM 27        /* requested at FEM port (EU limit, matches receiver); driver converts */
#define TRACKER_HOP_LIMIT 3

/* Node identity (unique node number, long and short name). */
#define TRACKER_NODE_NUM 0x00000000u   /* must be non-zero */
#define TRACKER_LONG_NAME "meshtastic-tracker"
#define TRACKER_SHORT_NAME "MT"

/* Sleep/wake and reporting. */
#define TRACKER_INTERVAL_DEFAULT_S 900
#define TRACKER_INTERVAL_FAST_S 300
#define TRACKER_MOVE_THRESHOLD_M 100
#define TRACKER_NODEINFO_HEARTBEAT_S 86400

/* Battery and charging thresholds (mV). */
#define TRACKER_CHARGING_ENTER_MV 13200
#define TRACKER_CHARGING_EXIT_MV 13000
#define TRACKER_LOW_BATT_MV 11890
#define TRACKER_LOW_BATT_CONFIRM_COUNT 3
#define TRACKER_LOW_BATT_CONFIRM_DELAY_S 60

/* BLE OTA window (cold boot only) and progress timeout, seconds. */
#define TRACKER_OTA_WINDOW_S 300
#define TRACKER_OTA_PROGRESS_TIMEOUT_S 60

/* GNSS timeouts (hot / cold) and strategy: "standby" or "power_down". */
#define TRACKER_GNSS_TIMEOUT_S 60
#define TRACKER_GNSS_COLD_TIMEOUT_S 90
#define TRACKER_GNSS_STRATEGY "standby"

/* RF front-end: "auto" (detect GPIO2), "gc1109" or "kct8103l". */
#define TRACKER_FEM "auto"
