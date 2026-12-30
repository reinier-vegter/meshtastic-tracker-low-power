#include "mesh_tx.h"

#include <string.h>

#include "board.h"
#include "esp_log.h"
#include "mbedtls/aes.h"
#include "mesh_format.h"
#include "mesh_frame.h"
#include "mesh_payload.h"
#include "radio.h"
#include "state.h"

#define MESH_DATA_BUF_LEN (MESH_MAX_FRAME_LEN - MESH_HEADER_LEN)

static const char *TAG = "mesh_tx";

static int mbedtls_ctr_encrypt(const uint8_t *key, size_t key_len,
                               const uint8_t nonce[MESH_NONCE_LEN],
                               const uint8_t *in, uint8_t *out, size_t len)
{
    int rc;
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    rc = mbedtls_aes_setkey_enc(&aes, key, (unsigned int)(key_len * 8));
    if (rc == 0) {
        uint8_t nonce_ctr[MESH_NONCE_LEN];
        memcpy(nonce_ctr, nonce, sizeof(nonce_ctr));
        size_t nc_off = 0;
        uint8_t stream_block[16];
        rc = mbedtls_aes_crypt_ctr(&aes, len, &nc_off, nonce_ctr, stream_block, in, out);
    }
    mbedtls_aes_free(&aes);
    return rc;
}

static esp_err_t send_data(const tracker_config_t *cfg, const uint8_t *data, size_t len)
{
    if (cfg == NULL || data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (len > MESH_MAX_FRAME_LEN - MESH_HEADER_LEN) {
        ESP_LOGE(TAG, "payload too large: %u bytes", (unsigned)len);
        return ESP_ERR_INVALID_SIZE;
    }

    uint8_t packet[MESH_MAX_FRAME_LEN];
    const uint32_t packet_id = state_take_packet_id();
    const size_t frame_len = mesh_frame_build(
        cfg->channel_name, cfg->psk, cfg->psk_len, cfg->node_num, cfg->hop_limit,
        packet_id, data, len, mbedtls_ctr_encrypt, packet, sizeof(packet));
    if (frame_len == 0) {
        ESP_LOGE(TAG, "frame build/encrypt failed");
        return ESP_FAIL;
    }

    esp_err_t err = radio_tx(packet, frame_len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "radio_tx failed: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t meshtx_send_position(const tracker_config_t *cfg, const tracker_fix_t *fix)
{
    if (cfg == NULL || fix == NULL || !fix->valid) {
        return ESP_ERR_INVALID_ARG;
    }

    mesh_position_input_t in = {
        .lat_e7 = fix->lat_e7,
        .lon_e7 = fix->lon_e7,
        .alt_m = fix->alt_m,
        .epoch_s = fix->epoch_s,
        .sats = fix->sats,
        .hdop_centi = fix->hdop_centi,
        .pdop_centi = fix->pdop_centi,
        .vdop_centi = fix->vdop_centi,
    };

    uint8_t data[MESH_DATA_BUF_LEN];
    size_t len = mesh_encode_position(&in, data, sizeof(data));
    if (len == 0) {
        ESP_LOGE(TAG, "position encode failed");
        return ESP_FAIL;
    }
    return send_data(cfg, data, len);
}

esp_err_t meshtx_send_telemetry(const tracker_config_t *cfg, const tracker_battery_t *battery,
                                bool has_time, uint32_t time_s, uint32_t uptime_s)
{
    if (cfg == NULL || battery == NULL || !battery->valid) {
        return ESP_ERR_INVALID_ARG;
    }

    mesh_telemetry_input_t in = {
        .battery_level = battery->percent,
        .battery_mv = battery->mv,
        .has_time = has_time,
        .epoch_s = time_s,
        .uptime_s = uptime_s,
    };

    uint8_t data[MESH_DATA_BUF_LEN];
    size_t len = mesh_encode_telemetry(&in, data, sizeof(data));
    if (len == 0) {
        ESP_LOGE(TAG, "telemetry encode failed");
        return ESP_FAIL;
    }
    return send_data(cfg, data, len);
}

esp_err_t meshtx_send_nodeinfo(const tracker_config_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    mesh_nodeinfo_input_t in = {
        .node_num = cfg->node_num,
        .long_name = cfg->long_name,
        .short_name = cfg->short_name,
        .hw_model = board_current()->hw_model,
    };

    uint8_t data[MESH_DATA_BUF_LEN];
    size_t len = mesh_encode_nodeinfo(&in, data, sizeof(data));
    if (len == 0) {
        ESP_LOGE(TAG, "nodeinfo encode failed");
        return ESP_FAIL;
    }
    return send_data(cfg, data, len);
}
