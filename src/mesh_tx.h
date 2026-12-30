#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "battery.h"
#include "config.h"
#include "esp_err.h"
#include "gnss.h"

/* Encodes and sends Meshtastic 2.7.26 POSITION_APP with want_ack=0 on the configured channel. */
esp_err_t meshtx_send_position(const tracker_config_t *cfg, const tracker_fix_t *fix);

/* Encodes and sends TELEMETRY_APP DeviceMetrics (battery voltage/percent, uptime and optional GPS time). */
esp_err_t meshtx_send_telemetry(const tracker_config_t *cfg, const tracker_battery_t *battery,
                                bool has_time, uint32_t time_s, uint32_t uptime_s);

/* Encodes and sends NODEINFO_APP for the configured node (hw_model 110). */
esp_err_t meshtx_send_nodeinfo(const tracker_config_t *cfg);
