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

/* Board: selected at build time by the PlatformIO environment / TRACKER_BOARD_INDEX
 * (default 0 = Heltec WiFi LoRa 32 V4; see boards/meshtastic/manifest.json for the
 * generated board ids and support/verification tiers). GNSS, radio/FEM and battery
 * sensing wiring come from the selected board descriptor. */

/* Sleep/wake and reporting. */
#define TRACKER_INTERVAL_DEFAULT_S 900
#define TRACKER_INTERVAL_FAST_S 300
#define TRACKER_MOVE_THRESHOLD_M 100
#define TRACKER_NODEINFO_HEARTBEAT_S 86400

/* Battery / power source. Choose one flavour; it sets pins, ADC calibration,
 * OCV curve, charging detection and low-battery policy:
 *   "none"          no battery sensing: USB 5 V adapter, power bank or bench power
 *   "liion_usb"     Heltec JST 1S Li-ion/LiPo charged through USB-C
 *   "liion_solar"   Heltec JST 1S Li-ion/LiPo charged from the V4 solar input
 *   "lead_acid_12v" 12 V flooded/wet-cell battery on the external divider (GPIO6/ADC1_CH5)
 *   "agm_gel_12v"   12 V AGM/gel battery on the external divider (GPIO6/ADC1_CH5)
 * Lead-acid/AGM/gel sleep at 10 % SoC by default; Li-ion at 0 %. Confirmed low
 * enters deep sleep and wakes hourly to check recovery (no GNSS/TX/BLE while low).
 * Solar charging is board hardware; "liion_solar" only adjusts recovery policy.
 * On a board with battery sensing, the board descriptor supplies the wiring/ADC
 * (and any reviewed board pack OCV); the flavour supplies chemistry/policy. The
 * explicit-wiring 12 V profiles keep the GPIO6/ADC1_CH5 divider above. Boards with
 * no supported battery ADC must use "none". */
#define TRACKER_BATTERY_TYPE "liion_usb"

/* Optional simple overrides (uncomment to change the flavour default): */
/* #define TRACKER_BATTERY_LOW_BATT_PCT 10 */
/* #define TRACKER_BATTERY_HARD_OFF 1 */ /* 1 = permanent deep sleep until reset, not hourly recheck */

/* Advanced overrides for custom hardware/chemistry (normally left unset; see
 * docs/hardware/12v-sense.md): TRACKER_BATTERY_ADC_MULTIPLIER,
 * TRACKER_BATTERY_GPIO, TRACKER_BATTERY_ADC_UNIT, TRACKER_BATTERY_ADC_CHANNEL,
 * TRACKER_BATTERY_CTRL_GPIO, TRACKER_BATTERY_CTRL_ACTIVE_HIGH,
 * TRACKER_BATTERY_CTRL_PULLUP, TRACKER_BATTERY_ADC_ATTEN_DB,
 * TRACKER_BATTERY_OCV_POINTS + TRACKER_BATTERY_OCV_MV, TRACKER_BATTERY_ABSENT_MV,
 * TRACKER_BATTERY_CHARGING_ENTER_MV + TRACKER_BATTERY_CHARGING_EXIT_MV (0/0 disables),
 * TRACKER_BATTERY_RECHECK_S, TRACKER_BATTERY_LOW_BATT_CONFIRM_COUNT,
 * TRACKER_BATTERY_LOW_BATT_CONFIRM_DELAY_S. */

/* BLE OTA base window (cold boot only; connected extension adds up to 600 s) and
 * progress timeout, seconds. */
#define TRACKER_OTA_WINDOW_S 300
#define TRACKER_OTA_PROGRESS_TIMEOUT_S 60

/* BLE OTA pairing PIN: 6 digits, 100000-999999. Entered in the phone's Bluetooth
 * pairing dialog. Change this before flashing; an invalid/missing PIN disables
 * only BLE OTA (USB recovery), not normal tracking. Never logged. */
#define TRACKER_OTA_PASSKEY 123456

/* GNSS timeouts (hot / cold) and sleep strategies for the fast cycle (charging,
 * moved, or fast hold active) and the slow cycle: "standby" or "power_down". */
#define TRACKER_GNSS_TIMEOUT_S 60
#define TRACKER_GNSS_COLD_TIMEOUT_S 90
#define TRACKER_GNSS_STRATEGY_FAST "standby"
#define TRACKER_GNSS_STRATEGY_SLOW "standby"

/* RF front-end: "auto" (detect GPIO2), "gc1109" or "kct8103l". */
#define TRACKER_FEM "auto"
