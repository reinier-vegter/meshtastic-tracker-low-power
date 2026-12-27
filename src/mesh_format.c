#include "mesh_format.h"
#include <string.h>

/* Meshtastic 2.7.26 Channels.h defaultpsk (public default channel key). */
static const uint8_t defaultpsk[16] = {
    0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59,
    0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01,
};

static void put_le32(uint8_t *out, uint32_t v)
{
    out[0] = (uint8_t)(v & 0xFF);
    out[1] = (uint8_t)((v >> 8) & 0xFF);
    out[2] = (uint8_t)((v >> 16) & 0xFF);
    out[3] = (uint8_t)((v >> 24) & 0xFF);
}

bool mesh_expand_psk(const uint8_t *psk, size_t psk_len,
                     uint8_t key[MESH_KEY_MAX_LEN], size_t *key_len)
{
    if (key == NULL || key_len == NULL)
        return false;
    memset(key, 0, MESH_KEY_MAX_LEN);
    *key_len = 0;

    if (psk == NULL || psk_len == 0 || psk_len > MESH_KEY_MAX_LEN)
        return false;

    if (psk_len == 1) {
        uint8_t alias = psk[0];
        if (alias == 0)
            return false; /* encryption disabled: not valid for the tracker */
        memcpy(key, defaultpsk, sizeof(defaultpsk));
        key[sizeof(defaultpsk) - 1] =
            (uint8_t)(key[sizeof(defaultpsk) - 1] + alias - 1);
        *key_len = sizeof(defaultpsk);
        return true;
    }

    memcpy(key, psk, psk_len);
    *key_len = (psk_len <= 16) ? 16 : 32;
    return true;
}

uint8_t mesh_channel_hash(const char *channel_name, const uint8_t *key, size_t key_len)
{
    uint8_t h = 0;
    if (channel_name != NULL) {
        for (const uint8_t *p = (const uint8_t *)channel_name; *p != '\0'; p++)
            h ^= *p;
    }
    if (key != NULL) {
        for (size_t i = 0; i < key_len; i++)
            h ^= key[i];
    }
    return h;
}

void mesh_build_header(uint8_t out[MESH_HEADER_LEN], uint32_t from, uint32_t id,
                       uint8_t hop_limit, uint8_t channel_hash)
{
    uint8_t hop = hop_limit & 0x07;

    put_le32(&out[0], 0xFFFFFFFFu); /* broadcast */
    put_le32(&out[4], from);
    put_le32(&out[8], id);
    out[12] = (uint8_t)(hop | (hop << 5)); /* want_ack=0, via_mqtt=0, hop_start=hop_limit */
    out[13] = channel_hash;
    out[14] = 0; /* next_hop */
    out[15] = (uint8_t)(from & 0xFF); /* relay_node */
}

void mesh_build_nonce(uint8_t out[MESH_NONCE_LEN], uint32_t packet_id, uint32_t from)
{
    memset(out, 0, MESH_NONCE_LEN);
    put_le32(&out[0], packet_id);
    put_le32(&out[8], from);
}

uint32_t mesh_packet_id_seed(uint32_t rnd)
{
    return rnd == 0 ? 1 : rnd;
}

uint32_t mesh_packet_id_next(uint32_t current)
{
    if (current == 0)
        return 1;
    uint32_t n = current + 1;
    return n == 0 ? 1 : n;
}
