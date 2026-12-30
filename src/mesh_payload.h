#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Pure Meshtastic 2.7.26 on-air payload encoders (no ESP-IDF dependencies).
 * Each encodes a serialized meshtastic_Data envelope { portnum, payload }:
 * POSITION_APP (3), TELEMETRY_APP (67), NODEINFO_APP (4).
 * Layout matches the Meshtastic 2.7.26 portnum/protobuf contract.
 * Returns bytes written to out, or 0 on error (NULL argument, buffer too small,
 * or encode failure). */

typedef struct {
    int32_t lat_e7;
    int32_t lon_e7;
    int32_t alt_m;
    uint32_t epoch_s;
    uint8_t sats;
    uint16_t hdop_centi;
    uint16_t pdop_centi;
    uint16_t vdop_centi;
} mesh_position_input_t;

typedef struct {
    uint8_t battery_level;
    uint16_t battery_mv;
    bool has_time;
    uint32_t epoch_s;
    uint32_t uptime_s;
} mesh_telemetry_input_t;

typedef struct {
    uint32_t node_num;
    const char *long_name;
    const char *short_name;
    uint16_t hw_model; /* Meshtastic HardwareModel enum (board catalog descriptor) */
} mesh_nodeinfo_input_t;

size_t mesh_encode_position(const mesh_position_input_t *in, uint8_t *out, size_t out_size);
size_t mesh_encode_telemetry(const mesh_telemetry_input_t *in, uint8_t *out, size_t out_size);
size_t mesh_encode_nodeinfo(const mesh_nodeinfo_input_t *in, uint8_t *out, size_t out_size);
