#include "mesh_payload.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "pb_encode.h"
#include "meshtastic/mesh.pb.h"
#include "meshtastic/portnums.pb.h"
#include "meshtastic/telemetry.pb.h"

/* meshtastic_Data.payload is a fixed 233-byte array. */
#define MESH_DATA_PAYLOAD_MAX 233u

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t i = 0;
    while (i + 1 < cap && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static size_t encode_data(meshtastic_PortNum portnum, const uint8_t *inner, size_t inner_len,
                          uint8_t *out, size_t out_size)
{
    if (out == NULL || out_size == 0 || inner_len == 0 || inner_len > MESH_DATA_PAYLOAD_MAX) {
        return 0;
    }

    meshtastic_Data data = meshtastic_Data_init_zero;
    data.portnum = portnum;
    data.payload.size = (pb_size_t)inner_len;
    memcpy(data.payload.bytes, inner, inner_len);

    pb_ostream_t stream = pb_ostream_from_buffer(out, out_size);
    if (!pb_encode(&stream, meshtastic_Data_fields, &data)) {
        return 0;
    }
    return stream.bytes_written;
}

size_t mesh_encode_position(const mesh_position_input_t *in, uint8_t *out, size_t out_size)
{
    if (in == NULL || out == NULL || out_size == 0) {
        return 0;
    }

    meshtastic_Position p = meshtastic_Position_init_zero;
    p.has_latitude_i = true;
    p.latitude_i = in->lat_e7;
    p.has_longitude_i = true;
    p.longitude_i = in->lon_e7;
    p.has_altitude = true;
    p.altitude = in->alt_m;
    p.time = in->epoch_s;
    p.location_source = meshtastic_Position_LocSource_LOC_INTERNAL;
    p.altitude_source = meshtastic_Position_AltSource_ALT_INTERNAL;
    p.timestamp = in->epoch_s;
    p.PDOP = in->pdop_centi;
    p.HDOP = in->hdop_centi;
    p.VDOP = in->vdop_centi;
    p.sats_in_view = in->sats;

    uint8_t inner[meshtastic_Position_size];
    pb_ostream_t stream = pb_ostream_from_buffer(inner, sizeof(inner));
    if (!pb_encode(&stream, meshtastic_Position_fields, &p)) {
        return 0;
    }
    return encode_data(meshtastic_PortNum_POSITION_APP, inner, stream.bytes_written, out, out_size);
}

size_t mesh_encode_telemetry(const mesh_telemetry_input_t *in, uint8_t *out, size_t out_size)
{
    if (in == NULL || out == NULL || out_size == 0) {
        return 0;
    }

    meshtastic_Telemetry t = meshtastic_Telemetry_init_zero;
    t.time = in->has_time ? in->epoch_s : 0;
    t.which_variant = meshtastic_Telemetry_device_metrics_tag;
    t.variant.device_metrics.has_battery_level = true;
    t.variant.device_metrics.battery_level = in->battery_level;
    t.variant.device_metrics.has_voltage = true;
    t.variant.device_metrics.voltage = (float)in->battery_mv / 1000.0f;
    t.variant.device_metrics.has_uptime_seconds = true;
    t.variant.device_metrics.uptime_seconds = in->uptime_s;

    uint8_t inner[meshtastic_Telemetry_size];
    pb_ostream_t stream = pb_ostream_from_buffer(inner, sizeof(inner));
    if (!pb_encode(&stream, meshtastic_Telemetry_fields, &t)) {
        return 0;
    }
    return encode_data(meshtastic_PortNum_TELEMETRY_APP, inner, stream.bytes_written, out, out_size);
}

size_t mesh_encode_nodeinfo(const mesh_nodeinfo_input_t *in, uint8_t *out, size_t out_size)
{
    if (in == NULL || in->long_name == NULL || in->short_name == NULL ||
        in->hw_model == 0 || in->hw_model > 255 || out == NULL || out_size == 0) {
        return 0;
    }

    meshtastic_NodeInfo ni = meshtastic_NodeInfo_init_zero;
    ni.num = in->node_num;
    ni.has_user = true;
    snprintf(ni.user.id, sizeof(ni.user.id), "!%08" PRIx32, in->node_num);
    copy_str(ni.user.long_name, sizeof(ni.user.long_name), in->long_name);
    copy_str(ni.user.short_name, sizeof(ni.user.short_name), in->short_name);
    ni.user.hw_model = (meshtastic_HardwareModel)in->hw_model;
    /* TX-only node: Client Mute role. */
    ni.user.role = meshtastic_Config_DeviceConfig_Role_CLIENT_MUTE;

    uint8_t inner[meshtastic_NodeInfo_size];
    pb_ostream_t stream = pb_ostream_from_buffer(inner, sizeof(inner));
    if (!pb_encode(&stream, meshtastic_NodeInfo_fields, &ni)) {
        return 0;
    }
    return encode_data(meshtastic_PortNum_NODEINFO_APP, inner, stream.bytes_written, out, out_size);
}
