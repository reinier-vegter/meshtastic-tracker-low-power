#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MESH_HEADER_LEN 16
#define MESH_NONCE_LEN 16
#define MESH_KEY_MAX_LEN 32

/* Expands a channel PSK like Meshtastic 2.7.26 Channels::getKey:
 * 1-byte alias -> 16-byte default key with last byte += alias - 1;
 * <16 bytes -> AES-128 key zero-padded; 16 bytes -> AES-128; <32 bytes -> AES-256 zero-padded; 32 -> AES-256.
 * Returns false for empty PSK or invalid lengths. */
bool mesh_expand_psk(const uint8_t *psk, size_t psk_len,
                     uint8_t key[MESH_KEY_MAX_LEN], size_t *key_len);

/* XOR(channel name bytes) XOR XOR(key bytes). */
uint8_t mesh_channel_hash(const char *channel_name, const uint8_t *key, size_t key_len);

/* Meshtastic 2.7.26 16-byte header: broadcast to, from, id, flags (hop_limit, want_ack=0,
 * via_mqtt=0, hop_start=hop_limit), channel hash, next_hop=0, relay_node=from & 0xFF. */
void mesh_build_header(uint8_t out[MESH_HEADER_LEN], uint32_t from, uint32_t id,
                       uint8_t hop_limit, uint8_t channel_hash);

/* Nonce: bytes 0-3 packet id LE, 4-7 zero, 8-11 from LE, 12-15 zero. */
void mesh_build_nonce(uint8_t out[MESH_NONCE_LEN], uint32_t packet_id, uint32_t from);

/* Nonzero seed derived from esp_random(); next skips 0 on wrap. */
uint32_t mesh_packet_id_seed(uint32_t rnd);
uint32_t mesh_packet_id_next(uint32_t current);
