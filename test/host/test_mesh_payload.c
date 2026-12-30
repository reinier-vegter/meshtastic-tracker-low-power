#include "mesh_payload.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pb_decode.h"
#include "meshtastic/mesh.pb.h"
#include "meshtastic/portnums.pb.h"
#include "meshtastic/telemetry.pb.h"

static int failures;

#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            failures++;                                                       \
        }                                                                     \
    } while (0)

#define CHECK_EQ(a, b)                                                        \
    do {                                                                      \
        long long _a = (long long)(a), _b = (long long)(b);                   \
        if (_a != _b) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s = %#llx, expected %#llx\n",       \
                    __FILE__, __LINE__, #a, _a, _b);                          \
            failures++;                                                       \
        }                                                                     \
    } while (0)

static bool decode_data(const uint8_t *buf, size_t len, meshtastic_Data *data)
{
    pb_istream_t stream = pb_istream_from_buffer(buf, len);
    if (!pb_decode(&stream, meshtastic_Data_fields, data)) {
        fprintf(stderr, "FAIL data decode: %s\n", PB_GET_ERROR(&stream));
        return false;
    }
    if (stream.bytes_left != 0) {
        fprintf(stderr, "FAIL data decode: %zu trailing bytes\n", stream.bytes_left);
        return false;
    }
    return true;
}

static bool decode_position(const uint8_t *buf, size_t len, meshtastic_Position *pos)
{
    pb_istream_t stream = pb_istream_from_buffer(buf, len);
    if (!pb_decode(&stream, meshtastic_Position_fields, pos)) {
        fprintf(stderr, "FAIL position decode: %s\n", PB_GET_ERROR(&stream));
        return false;
    }
    if (stream.bytes_left != 0) {
        fprintf(stderr, "FAIL position decode: %zu trailing bytes\n", stream.bytes_left);
        return false;
    }
    return true;
}

static bool decode_telemetry(const uint8_t *buf, size_t len, meshtastic_Telemetry *tel)
{
    pb_istream_t stream = pb_istream_from_buffer(buf, len);
    if (!pb_decode(&stream, meshtastic_Telemetry_fields, tel)) {
        fprintf(stderr, "FAIL telemetry decode: %s\n", PB_GET_ERROR(&stream));
        return false;
    }
    if (stream.bytes_left != 0) {
        fprintf(stderr, "FAIL telemetry decode: %zu trailing bytes\n", stream.bytes_left);
        return false;
    }
    return true;
}

static bool decode_nodeinfo(const uint8_t *buf, size_t len, meshtastic_NodeInfo *ni)
{
    pb_istream_t stream = pb_istream_from_buffer(buf, len);
    if (!pb_decode(&stream, meshtastic_NodeInfo_fields, ni)) {
        fprintf(stderr, "FAIL nodeinfo decode: %s\n", PB_GET_ERROR(&stream));
        return false;
    }
    if (stream.bytes_left != 0) {
        fprintf(stderr, "FAIL nodeinfo decode: %zu trailing bytes\n", stream.bytes_left);
        return false;
    }
    return true;
}

static void expect_bytes(const char *what, const uint8_t *actual, size_t actual_len,
                         const uint8_t *expect, size_t expect_len)
{
    if (actual_len != expect_len || memcmp(actual, expect, expect_len) != 0) {
        fprintf(stderr, "FAIL %s golden: got %zu bytes, expected %zu\n",
                what, actual_len, expect_len);
        fprintf(stderr, "  got: ");
        for (size_t i = 0; i < actual_len; i++)
            fprintf(stderr, "%02x ", actual[i]);
        fprintf(stderr, "\n  exp: ");
        for (size_t i = 0; i < expect_len; i++)
            fprintf(stderr, "%02x ", expect[i]);
        fprintf(stderr, "\n");
        failures++;
    }
}

static void test_position_positive(void)
{
    mesh_position_input_t in = {
        .lat_e7 = 527000000,
        .lon_e7 = 48900000,
        .alt_m = 12,
        .epoch_s = 1700000000u,
        .sats = 9,
        .hdop_centi = 85,
        .pdop_centi = 140,
        .vdop_centi = 65,
    };
    uint8_t out[260];
    size_t len = mesh_encode_position(&in, out, sizeof(out));
    CHECK(len > 0);

    meshtastic_Data data;
    CHECK(decode_data(out, len, &data));
    CHECK_EQ(data.portnum, meshtastic_PortNum_POSITION_APP);
    CHECK_EQ(data.portnum, 3);
    CHECK(data.payload.size > 0);

    meshtastic_Position pos;
    CHECK(decode_position(data.payload.bytes, data.payload.size, &pos));
    CHECK(pos.has_latitude_i);
    CHECK_EQ(pos.latitude_i, 527000000);
    CHECK(pos.has_longitude_i);
    CHECK_EQ(pos.longitude_i, 48900000);
    CHECK(pos.has_altitude);
    CHECK_EQ(pos.altitude, 12);
    CHECK_EQ(pos.time, 1700000000u);
    CHECK_EQ(pos.location_source, meshtastic_Position_LocSource_LOC_INTERNAL);
    CHECK_EQ(pos.altitude_source, meshtastic_Position_AltSource_ALT_INTERNAL);
    CHECK_EQ(pos.timestamp, 1700000000u);
    CHECK_EQ(pos.PDOP, 140);
    CHECK_EQ(pos.HDOP, 85);
    CHECK_EQ(pos.VDOP, 65);
    CHECK_EQ(pos.sats_in_view, 9);
    CHECK_EQ(pos.precision_bits, 0);
}

static void test_position_negative(void)
{
    mesh_position_input_t in = {
        .lat_e7 = -338688000,
        .lon_e7 = -701234567,
        .alt_m = -5,
        .epoch_s = 1700000123u,
        .sats = 11,
        .hdop_centi = 90,
        .pdop_centi = 150,
        .vdop_centi = 120,
    };
    uint8_t out[260];
    size_t len = mesh_encode_position(&in, out, sizeof(out));
    CHECK(len > 0);

    meshtastic_Data data;
    CHECK(decode_data(out, len, &data));
    CHECK_EQ(data.portnum, meshtastic_PortNum_POSITION_APP);

    meshtastic_Position pos;
    CHECK(decode_position(data.payload.bytes, data.payload.size, &pos));
    CHECK(pos.has_latitude_i);
    CHECK_EQ(pos.latitude_i, -338688000);
    CHECK(pos.has_longitude_i);
    CHECK_EQ(pos.longitude_i, -701234567);
    CHECK(pos.has_altitude);
    CHECK_EQ(pos.altitude, -5);
    CHECK_EQ(pos.time, 1700000123u);
    CHECK_EQ(pos.timestamp, 1700000123u);
    CHECK_EQ(pos.location_source, meshtastic_Position_LocSource_LOC_INTERNAL);
    CHECK_EQ(pos.altitude_source, meshtastic_Position_AltSource_ALT_INTERNAL);
    CHECK_EQ(pos.PDOP, 150);
    CHECK_EQ(pos.HDOP, 90);
    CHECK_EQ(pos.VDOP, 120);
    CHECK_EQ(pos.sats_in_view, 11);
}

static void test_position_golden(void)
{
    /* Hand-computed protobuf (field numbers from Meshtastic 2.7.26 mesh.proto):
     * Position: 1 lat sfixed32, 2 lon sfixed32, 3 alt int32, 4 time fixed32,
     * 5 location_source, 6 altitude_source, 7 timestamp fixed32, 11 PDOP,
     * 12 HDOP, 13 VDOP, 19 sats_in_view; Data: 1 portnum, 2 payload. */
    mesh_position_input_t in = {
        .lat_e7 = 1,
        .lon_e7 = 2,
        .alt_m = 3,
        .epoch_s = 4,
        .sats = 5,
        .hdop_centi = 6,
        .pdop_centi = 7,
        .vdop_centi = 8,
    };
    static const uint8_t expect[] = {
        0x08, 0x03, 0x12, 0x23,
        0x0d, 0x01, 0x00, 0x00, 0x00,
        0x15, 0x02, 0x00, 0x00, 0x00,
        0x18, 0x03,
        0x25, 0x04, 0x00, 0x00, 0x00,
        0x28, 0x02,
        0x30, 0x02,
        0x3d, 0x04, 0x00, 0x00, 0x00,
        0x58, 0x07,
        0x60, 0x06,
        0x68, 0x08,
        0x98, 0x01, 0x05,
    };
    uint8_t out[260];
    size_t len = mesh_encode_position(&in, out, sizeof(out));
    CHECK_EQ(len, sizeof(expect));
    expect_bytes("position", out, len, expect, sizeof(expect));
}

static void test_telemetry_with_time(void)
{
    mesh_telemetry_input_t in = {
        .battery_level = 87,
        .battery_mv = 12345,
        .has_time = true,
        .epoch_s = 1700000000u,
        .uptime_s = 3600,
    };
    uint8_t out[260];
    size_t len = mesh_encode_telemetry(&in, out, sizeof(out));
    CHECK(len > 0);

    meshtastic_Data data;
    CHECK(decode_data(out, len, &data));
    CHECK_EQ(data.portnum, meshtastic_PortNum_TELEMETRY_APP);
    CHECK_EQ(data.portnum, 67);

    meshtastic_Telemetry tel;
    CHECK(decode_telemetry(data.payload.bytes, data.payload.size, &tel));
    CHECK_EQ(tel.time, 1700000000u);
    CHECK_EQ(tel.which_variant, meshtastic_Telemetry_device_metrics_tag);
    CHECK(tel.variant.device_metrics.has_battery_level);
    CHECK_EQ(tel.variant.device_metrics.battery_level, 87);
    CHECK(tel.variant.device_metrics.has_voltage);
    CHECK(fabsf(tel.variant.device_metrics.voltage - 12.345f) < 1e-4f);
    CHECK(tel.variant.device_metrics.has_uptime_seconds);
    CHECK_EQ(tel.variant.device_metrics.uptime_seconds, 3600);
}

static void test_telemetry_without_time(void)
{
    mesh_telemetry_input_t in = {
        .battery_level = 50,
        .battery_mv = 12000,
        .has_time = false,
        .epoch_s = 1700000000u,
        .uptime_s = 98765,
    };
    uint8_t out[260];
    size_t len = mesh_encode_telemetry(&in, out, sizeof(out));
    CHECK(len > 0);

    meshtastic_Data data;
    CHECK(decode_data(out, len, &data));
    CHECK_EQ(data.portnum, meshtastic_PortNum_TELEMETRY_APP);

    meshtastic_Telemetry tel;
    CHECK(decode_telemetry(data.payload.bytes, data.payload.size, &tel));
    CHECK_EQ(tel.time, 0);
    CHECK_EQ(tel.which_variant, meshtastic_Telemetry_device_metrics_tag);
    CHECK(tel.variant.device_metrics.has_battery_level);
    CHECK_EQ(tel.variant.device_metrics.battery_level, 50);
    CHECK(tel.variant.device_metrics.has_voltage);
    CHECK(fabsf(tel.variant.device_metrics.voltage - 12.0f) < 1e-4f);
    CHECK(tel.variant.device_metrics.has_uptime_seconds);
    CHECK_EQ(tel.variant.device_metrics.uptime_seconds, 98765);
}

static void test_telemetry_golden(void)
{
    /* Telemetry: 1 time fixed32 (omitted when 0), 2 device_metrics;
     * DeviceMetrics: 1 battery_level uint32, 2 voltage float (IEEE754 LE),
     * 5 uptime_seconds uint32; Data: 1 portnum (67 = 0x43), 2 payload. */
    mesh_telemetry_input_t in = {
        .battery_level = 50,
        .battery_mv = 12000,
        .has_time = false,
        .epoch_s = 123,
        .uptime_s = 1234,
    };
    static const uint8_t expect[] = {
        0x08, 0x43, 0x12, 0x0c,
        0x12, 0x0a,
        0x08, 0x32,
        0x15, 0x00, 0x00, 0x40, 0x41,
        0x28, 0xd2, 0x09,
    };
    uint8_t out[260];
    size_t len = mesh_encode_telemetry(&in, out, sizeof(out));
    CHECK_EQ(len, sizeof(expect));
    expect_bytes("telemetry", out, len, expect, sizeof(expect));
}

static void test_nodeinfo(void)
{
    mesh_nodeinfo_input_t in = {
        .node_num = 0x12345678u,
        .long_name = "Test Tracker",
        .short_name = "TT",
        .hw_model = meshtastic_HardwareModel_HELTEC_V4,
    };
    uint8_t out[260];
    size_t len = mesh_encode_nodeinfo(&in, out, sizeof(out));
    CHECK(len > 0);

    meshtastic_Data data;
    CHECK(decode_data(out, len, &data));
    CHECK_EQ(data.portnum, meshtastic_PortNum_NODEINFO_APP);
    CHECK_EQ(data.portnum, 4);

    meshtastic_NodeInfo ni;
    CHECK(decode_nodeinfo(data.payload.bytes, data.payload.size, &ni));
    CHECK_EQ(ni.num, 0x12345678u);
    CHECK(ni.has_user);
    CHECK(strcmp(ni.user.id, "!12345678") == 0);
    CHECK(strcmp(ni.user.long_name, "Test Tracker") == 0);
    CHECK(strcmp(ni.user.short_name, "TT") == 0);
    CHECK_EQ(ni.user.hw_model, meshtastic_HardwareModel_HELTEC_V4);
    CHECK_EQ(ni.user.hw_model, 110);
    CHECK_EQ(ni.user.role, meshtastic_Config_DeviceConfig_Role_CLIENT_MUTE);

    /* Board catalog hardware model is carried through NodeInfo unchanged. */
    in.hw_model = meshtastic_HardwareModel_HELTEC_V4_R8;
    len = mesh_encode_nodeinfo(&in, out, sizeof(out));
    CHECK(len > 0);
    CHECK(decode_data(out, len, &data));
    CHECK(decode_nodeinfo(data.payload.bytes, data.payload.size, &ni));
    CHECK_EQ(ni.user.hw_model, meshtastic_HardwareModel_HELTEC_V4_R8);
    CHECK_EQ(ni.user.hw_model, 132);
}

static void test_nodeinfo_golden(void)
{
    /* NodeInfo: 1 num uint32, 2 user; User: 1 id string, 2 long_name,
     * 3 short_name, 4 macaddr fixed-length bytes (always emitted as 6 zero
     * bytes by nanopb), 5 hw_model (110 = 0x6e), 7 role (Client Mute = 1).
     * Data: 1 portnum (4), 2 payload. */
    mesh_nodeinfo_input_t in = {
        .node_num = 0x12345678u,
        .long_name = "Test",
        .short_name = "TT",
        .hw_model = meshtastic_HardwareModel_HELTEC_V4,
    };
    static const uint8_t expect[] = {
        0x08, 0x04, 0x12, 0x29,
        0x08, 0xf8, 0xac, 0xd1, 0x91, 0x01,
        0x12, 0x21,
        0x0a, 0x09, '!', '1', '2', '3', '4', '5', '6', '7', '8',
        0x12, 0x04, 'T', 'e', 's', 't',
        0x1a, 0x02, 'T', 'T',
        0x22, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x28, 0x6e,
        0x38, 0x01,
    };
    uint8_t out[260];
    size_t len = mesh_encode_nodeinfo(&in, out, sizeof(out));
    CHECK_EQ(len, sizeof(expect));
    expect_bytes("nodeinfo", out, len, expect, sizeof(expect));
}

static void test_name_truncation_and_errors(void)
{
    const char *long_name_50 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwx";
    CHECK_EQ(strlen(long_name_50), 50);
    mesh_nodeinfo_input_t in = {
        .node_num = 1,
        .long_name = long_name_50,
        .short_name = "TOOLONG",
        .hw_model = meshtastic_HardwareModel_HELTEC_V4,
    };
    uint8_t out[260];
    size_t len = mesh_encode_nodeinfo(&in, out, sizeof(out));
    CHECK(len > 0);
    meshtastic_Data data;
    CHECK(decode_data(out, len, &data));
    meshtastic_NodeInfo ni;
    CHECK(decode_nodeinfo(data.payload.bytes, data.payload.size, &ni));
    CHECK_EQ(strlen(ni.user.long_name), 39);
    CHECK(strncmp(ni.user.long_name, long_name_50, 39) == 0);
    CHECK_EQ(strlen(ni.user.short_name), 4);
    CHECK(strcmp(ni.user.short_name, "TOOL") == 0);

    mesh_position_input_t pos = {0};
    mesh_telemetry_input_t telemetry = {0};
    mesh_nodeinfo_input_t ni_in = {.node_num = 1, .long_name = "a", .short_name = "b", .hw_model = 110};
    CHECK_EQ(mesh_encode_position(NULL, out, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_position(&pos, NULL, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_position(&pos, out, 0), 0);
    CHECK_EQ(mesh_encode_position(&pos, out, 5), 0);
    CHECK_EQ(mesh_encode_telemetry(NULL, out, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_telemetry(&telemetry, out, 1), 0);
    CHECK_EQ(mesh_encode_nodeinfo(NULL, out, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_nodeinfo(&(mesh_nodeinfo_input_t){1, NULL, "b", 110}, out, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_nodeinfo(&(mesh_nodeinfo_input_t){1, "a", NULL, 110}, out, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_nodeinfo(&(mesh_nodeinfo_input_t){1, "a", "b", 0}, out, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_nodeinfo(&(mesh_nodeinfo_input_t){1, "a", "b", 256}, out, sizeof(out)), 0);
    CHECK_EQ(mesh_encode_nodeinfo(&ni_in, out, 4), 0);
}

int main(void)
{
    test_position_positive();
    test_position_negative();
    test_position_golden();
    test_telemetry_with_time();
    test_telemetry_without_time();
    test_telemetry_golden();
    test_nodeinfo();
    test_nodeinfo_golden();
    test_name_truncation_and_errors();

    if (failures != 0) {
        fprintf(stderr, "test_mesh_payload: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_mesh_payload: PASS\n");
    return 0;
}
