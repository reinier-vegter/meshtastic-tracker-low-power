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

/* Battery sensing. Defaults match Meshtastic's Heltec V4 variant: on-board
 * lithium battery on GPIO1 / ADC1_CH0, 2.5 dB attenuation, multiplier 4.9 * 1.045,
 * and the default Li-ion/LiPo OCV table. Set TRACKER_BATTERY_ENABLE to 0 when
 * there is no battery: measurement, telemetry and low-battery protection are skipped. */
#define TRACKER_BATTERY_ENABLE 1
#define TRACKER_BATTERY_GPIO 1
#define TRACKER_BATTERY_ADC_CHANNEL 0       /* ADC1 channel for the GPIO above */
#define TRACKER_BATTERY_CTRL_GPIO 37        /* Heltec V4 divider enable; -1 if none */
#define TRACKER_BATTERY_CTRL_ACTIVE_HIGH 1  /* 0 if the enable pin is active low */
#define TRACKER_BATTERY_ADC_ATTEN_DB 2.5f   /* 0, 2.5, 6 or 12 dB */
#define TRACKER_BATTERY_ADC_MULTIPLIER 5.1205f /* 4.9 * 1.045 (Meshtastic default) */
#define TRACKER_BATTERY_OCV_POINTS 11
#define TRACKER_BATTERY_OCV_MV 4190, 4050, 3990, 3890, 3800, 3720, 3630, 3530, 3420, 3300, 3100

/* Charging latch and low-battery thresholds (mV). Li-ion/LiPo defaults. */
#define TRACKER_BATTERY_CHARGING_ENTER_MV 4200
#define TRACKER_BATTERY_CHARGING_EXIT_MV 4100
/* Below this voltage treat the battery as absent (USB bench power): skip
 * low-battery protection, telemetry and deep sleep. 0 disables. Must be
 * below TRACKER_BATTERY_LOW_BATT_MV when nonzero. */
#define TRACKER_BATTERY_ABSENT_MV 0
#define TRACKER_BATTERY_LOW_BATT_MV 3100
#define TRACKER_BATTERY_LOW_BATT_CONFIRM_COUNT 3
#define TRACKER_BATTERY_LOW_BATT_CONFIRM_DELAY_S 60

/* 12 V lead-acid divider override (GPIO6 / ADC1_CH5, 1 MOhm + 510 kOhm over 100 kOhm,
 * see docs/hardware/12v-sense.md). Replace the battery block above with these values:
#define TRACKER_BATTERY_GPIO 6
#define TRACKER_BATTERY_ADC_CHANNEL 5
#define TRACKER_BATTERY_CTRL_GPIO -1
#define TRACKER_BATTERY_ADC_ATTEN_DB 2.5f
#define TRACKER_BATTERY_ADC_MULTIPLIER 16.44f
#define TRACKER_BATTERY_OCV_POINTS 11
#define TRACKER_BATTERY_OCV_MV 12650, 12570, 12490, 12410, 12320, 12240, 12170, 12100, 12020, 11960, 11890
#define TRACKER_BATTERY_CHARGING_ENTER_MV 13200
#define TRACKER_BATTERY_CHARGING_EXIT_MV 13000
#define TRACKER_BATTERY_ABSENT_MV 6000
#define TRACKER_BATTERY_LOW_BATT_MV 11890
 */

/* BLE OTA base window (cold boot only; connected extension adds up to 600 s) and
 * progress timeout, seconds. */
#define TRACKER_OTA_WINDOW_S 300
#define TRACKER_OTA_PROGRESS_TIMEOUT_S 60

/* BLE OTA pairing PIN: 6 digits, 100000-999999. Entered in the phone's Bluetooth
 * pairing dialog. Change this before flashing; an invalid/missing PIN disables
 * only BLE OTA (USB recovery), not normal tracking. Never logged. */
#define TRACKER_OTA_PASSKEY 123456

/* GNSS timeouts (hot / cold) and strategy: "standby" or "power_down". */
#define TRACKER_GNSS_TIMEOUT_S 60
#define TRACKER_GNSS_COLD_TIMEOUT_S 90
#define TRACKER_GNSS_STRATEGY "standby"

/* RF front-end: "auto" (detect GPIO2), "gc1109" or "kct8103l". */
#define TRACKER_FEM "auto"
