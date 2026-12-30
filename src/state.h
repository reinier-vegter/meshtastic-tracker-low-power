#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_attr.h"

#define TRACKER_RTC_MAGIC 0x42543152u /* "BT1R" */
#define TRACKER_RTC_VERSION 3u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved0;
    bool charging_latched;
    bool last_pos_valid;
    uint8_t low_batt_count;
    uint8_t reserved1;
    int32_t last_lat_e7;
    int32_t last_lon_e7;
    uint32_t packet_id;
    uint32_t uptime_s;
    uint32_t fast_hold_until_s; /* uptime deadline: stay fast after charging/movement */
    uint32_t nodeinfo_sent_uptime_s;
    bool nodeinfo_sent;
    bool gnss_powered_off; /* previous cycle drove VGNSS off: next fix needs cold timeout */
} tracker_rtc_state_t;

extern tracker_rtc_state_t g_rtc_state;

/* Validates RTC state. On non-deep-sleep resets seeds a nonzero random packet ID
 * and clears the low-battery confirmation counter, charging latch and fast hold. */
void state_init(bool deep_sleep_wake);

/* Returns the next packet ID (nonzero) and advances the RTC counter. */
uint32_t state_take_packet_id(void);
