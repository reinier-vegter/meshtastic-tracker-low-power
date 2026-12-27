#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <openssl/evp.h>

#include "mesh_frame.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

/* Independent AES-CTR (OpenSSL) so the host test does not depend on mbedTLS. */
static int openssl_ctr(const uint8_t *key, size_t key_len,
                       const uint8_t nonce[MESH_NONCE_LEN],
                       const uint8_t *in, uint8_t *out, size_t len)
{
    const EVP_CIPHER *cipher = NULL;
    if (key_len == 16) {
        cipher = EVP_aes_128_ctr();
    } else if (key_len == 32) {
        cipher = EVP_aes_256_ctr();
    } else {
        return -1;
    }

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (ctx == NULL) {
        return -1;
    }
    int ok = EVP_EncryptInit_ex(ctx, cipher, NULL, key, nonce) == 1;
    int outl = 0;
    if (ok && len > 0) {
        ok = EVP_EncryptUpdate(ctx, out, &outl, in, (int)len) == 1;
    }
    int finl = 0;
    if (ok) {
        ok = EVP_EncryptFinal_ex(ctx, out + outl, &finl) == 1;
    }
    EVP_CIPHER_CTX_free(ctx);
    return (ok && (size_t)(outl + finl) == len) ? 0 : -1;
}

static int fail_ctr(const uint8_t *key, size_t key_len, const uint8_t nonce[MESH_NONCE_LEN],
                    const uint8_t *in, uint8_t *out, size_t len)
{
    (void)key; (void)key_len; (void)nonce; (void)in; (void)out; (void)len;
    return -1;
}

static size_t hex_decode(const char *hex, uint8_t *out, size_t cap)
{
    const size_t n = strlen(hex);
    if (n % 2 != 0 || n / 2 > cap) {
        return 0;
    }
    for (size_t i = 0; i < n / 2; i++) {
        unsigned int v = 0;
        if (sscanf(hex + 2 * i, "%2x", &v) != 1) {
            return 0;
        }
        out[i] = (uint8_t)v;
    }
    return n / 2;
}

int main(void)
{
    /* Fixed inputs: AES-128 key, channel "TestChan", 40-byte payload (3 CTR blocks). */
    const char *channel = "TestChan";
    const uint8_t psk[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff,
    };
    const uint32_t node = 0x12345678u;
    const uint32_t packet_id = 0x0a0b0c0du;
    const uint8_t hop = 3;
    uint8_t payload[40];
    for (size_t i = 0; i < sizeof(payload); i++) {
        payload[i] = (uint8_t)i;
    }

    /* Expected frame (header + AES-CTR ciphertext), computed independently:
     * hash=0x12; nonce 0d0c0b0a 00000000 78563412 00000000. */
    const char *expected_hex =
        "ffffffff785634120d0c0b0a63120078"
        "d936ce15307f69b5019fc2d64b6f4e10e64e894d24e53cfde08a6c04bd2a0f32"
        "a44ef6f1e986db77";
    uint8_t expected[64];
    const size_t expected_len = hex_decode(expected_hex, expected, sizeof(expected));
    CHECK(expected_len == 56);

    uint8_t frame[255];
    const size_t frame_len = mesh_frame_build(channel, psk, sizeof(psk), node, hop, packet_id,
                                              payload, sizeof(payload), openssl_ctr,
                                              frame, sizeof(frame));
    CHECK(frame_len == expected_len);
    CHECK(memcmp(frame, expected, expected_len) == 0);

    /* Payload longer than 16 bytes covers the second CTR block; 40 bytes covers the third. */
    CHECK(memcmp(frame + 16 + 16, expected + 16 + 16, 24) == 0);

    /* AES-256 key: expansion and encryption round-trip with the same builder. */
    uint8_t psk256[32];
    for (size_t i = 0; i < sizeof(psk256); i++) {
        psk256[i] = (uint8_t)(0xa0 + i);
    }
    uint8_t frame256[255];
    const size_t len256 = mesh_frame_build(channel, psk256, sizeof(psk256), node, hop, packet_id,
                                           payload, sizeof(payload), openssl_ctr,
                                           frame256, sizeof(frame256));
    CHECK(len256 == 16 + sizeof(payload));
    const uint32_t to_le = ((uint32_t)frame256[3] << 24) | ((uint32_t)frame256[2] << 16) |
                           ((uint32_t)frame256[1] << 8) | (uint32_t)frame256[0];
    CHECK(to_le == 0xffffffffu);
    CHECK(frame256[4] == 0x78 && frame256[5] == 0x56 && frame256[6] == 0x34 && frame256[7] == 0x12);

    /* Failures: encryption error, bad PSK, oversized payload, small output buffer. */
    CHECK(mesh_frame_build(channel, psk, sizeof(psk), node, hop, packet_id,
                           payload, sizeof(payload), fail_ctr, frame, sizeof(frame)) == 0);
    CHECK(mesh_frame_build(channel, psk, 0, node, hop, packet_id,
                           payload, sizeof(payload), openssl_ctr, frame, sizeof(frame)) == 0);
    uint8_t big[240];
    memset(big, 0x5a, sizeof(big));
    CHECK(mesh_frame_build(channel, psk, sizeof(psk), node, hop, packet_id,
                           big, sizeof(big), openssl_ctr, frame, sizeof(frame)) == 0);
    CHECK(mesh_frame_build(channel, psk, sizeof(psk), node, hop, packet_id,
                           payload, sizeof(payload), openssl_ctr, frame, expected_len - 1) == 0);

    printf("mesh_frame: all checks passed\n");
    return 0;
}
