#include "mesh_frame.h"

#include <string.h>

size_t mesh_frame_build(const char *channel_name, const uint8_t *psk, size_t psk_len,
                        uint32_t node_num, uint8_t hop_limit, uint32_t packet_id,
                        const uint8_t *payload, size_t payload_len,
                        mesh_ctr_encrypt_fn encrypt,
                        uint8_t *out, size_t out_capacity)
{
    if (channel_name == NULL || psk == NULL || payload == NULL || payload_len == 0 ||
        encrypt == NULL || out == NULL) {
        return 0;
    }
    if (payload_len > MESH_MAX_FRAME_LEN - MESH_HEADER_LEN ||
        out_capacity < MESH_HEADER_LEN + payload_len) {
        return 0;
    }

    uint8_t key[MESH_KEY_MAX_LEN];
    size_t key_len = 0;
    if (!mesh_expand_psk(psk, psk_len, key, &key_len)) {
        return 0;
    }

    const uint8_t channel_hash = mesh_channel_hash(channel_name, key, key_len);
    mesh_build_header(out, node_num, packet_id, hop_limit, channel_hash);

    uint8_t nonce[MESH_NONCE_LEN];
    mesh_build_nonce(nonce, packet_id, node_num);

    const int rc = encrypt(key, key_len, nonce, payload, out + MESH_HEADER_LEN, payload_len);
    memset(key, 0, sizeof(key));
    if (rc != 0) {
        return 0;
    }
    return MESH_HEADER_LEN + payload_len;
}
