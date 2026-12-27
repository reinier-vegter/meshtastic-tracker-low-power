#pragma once

#include <stddef.h>
#include <stdint.h>

#include "mesh_format.h"

#define MESH_MAX_FRAME_LEN 255u

/* AES-CTR encrypts in[0..len) to out[0..len) with the expanded key and 16-byte nonce.
 * Returns 0 on success, non-zero on failure. */
typedef int (*mesh_ctr_encrypt_fn)(const uint8_t *key, size_t key_len,
                                   const uint8_t nonce[MESH_NONCE_LEN],
                                   const uint8_t *in, uint8_t *out, size_t len);

/* Builds one complete Meshtastic 2.7.26 frame: 16-byte header followed by the
 * AES-CTR encrypted payload. Returns the frame length, or 0 on error
 * (invalid arguments, unsupported PSK, payload too large, encryption failure). */
size_t mesh_frame_build(const char *channel_name, const uint8_t *psk, size_t psk_len,
                        uint32_t node_num, uint8_t hop_limit, uint32_t packet_id,
                        const uint8_t *payload, size_t payload_len,
                        mesh_ctr_encrypt_fn encrypt,
                        uint8_t *out, size_t out_capacity);
