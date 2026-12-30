#include "state.h"
#include "mesh_format.h"
#include "esp_random.h"
#include <string.h>

RTC_DATA_ATTR tracker_rtc_state_t g_rtc_state;

static uint32_t seed_packet_id(void)
{
    uint32_t id = mesh_packet_id_seed(esp_random());
    return id == 0 ? 1 : id;
}

void state_init(bool deep_sleep_wake)
{
    bool valid = (g_rtc_state.magic == TRACKER_RTC_MAGIC &&
                  g_rtc_state.version == TRACKER_RTC_VERSION);

    if (!valid) {
        memset(&g_rtc_state, 0, sizeof(g_rtc_state));
        g_rtc_state.magic = TRACKER_RTC_MAGIC;
        g_rtc_state.version = TRACKER_RTC_VERSION;
        g_rtc_state.charging_latched = false;
        g_rtc_state.last_pos_valid = false;
        g_rtc_state.last_lat_e7 = 0;
        g_rtc_state.last_lon_e7 = 0;
        g_rtc_state.low_batt_count = 0;
        g_rtc_state.packet_id = 0;
        g_rtc_state.uptime_s = 0;
        g_rtc_state.fast_hold_until_s = 0;
        g_rtc_state.nodeinfo_sent = false;
        g_rtc_state.nodeinfo_sent_uptime_s = 0;
    }

    if (!valid || !deep_sleep_wake) {
        g_rtc_state.packet_id = seed_packet_id();
        g_rtc_state.low_batt_count = 0;
        g_rtc_state.charging_latched = false;
        g_rtc_state.fast_hold_until_s = 0;
    }
}

uint32_t state_take_packet_id(void)
{
    if (g_rtc_state.packet_id == 0) {
        g_rtc_state.packet_id = seed_packet_id();
    }
    uint32_t id = g_rtc_state.packet_id;
    g_rtc_state.packet_id = mesh_packet_id_next(id);
    if (g_rtc_state.packet_id == 0) {
        g_rtc_state.packet_id = 1;
    }
    return id;
}
