#include "mesh_format.h"

#include <stdio.h>
#include <string.h>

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
            fprintf(stderr, "FAIL %s:%d: %s = 0x%llx, expected 0x%llx\n",     \
                    __FILE__, __LINE__, #a, _a, _b);                          \
            failures++;                                                       \
        }                                                                     \
    } while (0)

static const uint8_t DEFAULT_PSK[16] = {
    0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59,
    0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01,
};

static void test_psk_expand(void)
{
    uint8_t key[MESH_KEY_MAX_LEN];
    size_t key_len;

    /* 1-byte alias 1: default key unchanged */
    {
        uint8_t psk[1] = {1};
        CHECK(mesh_expand_psk(psk, 1, key, &key_len));
        CHECK_EQ(key_len, 16);
        CHECK(memcmp(key, DEFAULT_PSK, 16) == 0);
    }
    /* alias 2: last byte += 1 */
    {
        uint8_t psk[1] = {2};
        uint8_t expect[16];
        memcpy(expect, DEFAULT_PSK, 16);
        expect[15] = 0x02;
        CHECK(mesh_expand_psk(psk, 1, key, &key_len));
        CHECK_EQ(key_len, 16);
        CHECK(memcmp(key, expect, 16) == 0);
    }
    /* alias 255: last byte wraps additively to 0xff, rest default */
    {
        uint8_t psk[1] = {255};
        uint8_t expect[16];
        memcpy(expect, DEFAULT_PSK, 16);
        expect[15] = (uint8_t)(0x01 + 255 - 1);
        CHECK(mesh_expand_psk(psk, 1, key, &key_len));
        CHECK_EQ(key_len, 16);
        CHECK(memcmp(key, expect, 16) == 0);
    }
    /* alias 0: invalid */
    {
        uint8_t psk[1] = {0};
        CHECK(!mesh_expand_psk(psk, 1, key, &key_len));
    }
    /* 16-byte key exact */
    {
        uint8_t psk[16];
        for (int i = 0; i < 16; i++)
            psk[i] = (uint8_t)(0xA0 + i);
        CHECK(mesh_expand_psk(psk, 16, key, &key_len));
        CHECK_EQ(key_len, 16);
        CHECK(memcmp(key, psk, 16) == 0);
    }
    /* 32-byte key exact */
    {
        uint8_t psk[32];
        for (int i = 0; i < 32; i++)
            psk[i] = (uint8_t)(i * 7 + 3);
        CHECK(mesh_expand_psk(psk, 32, key, &key_len));
        CHECK_EQ(key_len, 32);
        CHECK(memcmp(key, psk, 32) == 0);
    }
    /* 15-byte key padded to 16 with zeros */
    {
        uint8_t psk[15];
        for (int i = 0; i < 15; i++)
            psk[i] = (uint8_t)(0x10 + i);
        memset(key, 0xAA, sizeof(key));
        CHECK(mesh_expand_psk(psk, 15, key, &key_len));
        CHECK_EQ(key_len, 16);
        CHECK(memcmp(key, psk, 15) == 0);
        CHECK_EQ(key[15], 0);
    }
    /* 17-byte key padded to 32 with zeros */
    {
        uint8_t psk[17];
        for (int i = 0; i < 17; i++)
            psk[i] = (uint8_t)(0x20 + i);
        memset(key, 0xAA, sizeof(key));
        CHECK(mesh_expand_psk(psk, 17, key, &key_len));
        CHECK_EQ(key_len, 32);
        CHECK(memcmp(key, psk, 17) == 0);
        for (int i = 17; i < 32; i++)
            CHECK_EQ(key[i], 0);
    }
    /* invalid lengths and NULL arguments */
    {
        uint8_t psk[33];
        memset(psk, 0x55, sizeof(psk));
        CHECK(!mesh_expand_psk(NULL, 16, key, &key_len));
        CHECK(!mesh_expand_psk(psk, 0, key, &key_len));
        CHECK(!mesh_expand_psk(psk, 33, key, &key_len));
        CHECK(!mesh_expand_psk(psk, 16, NULL, &key_len));
        CHECK(!mesh_expand_psk(psk, 16, key, NULL));
    }
}

static void test_channel_hash(void)
{
    uint8_t key[MESH_KEY_MAX_LEN];
    size_t key_len;
    uint8_t alias1[1] = {1};

    /* Golden values computed from Meshtastic 2.7.26 Channels.cpp behavior. */
    CHECK(mesh_expand_psk(alias1, 1, key, &key_len));
    CHECK_EQ(mesh_channel_hash("LongFast", key, key_len), 0x08);

    /* 16-byte key: only last byte 0x34; name XOR = 0x0a -> 0x3e */
    {
        uint8_t psk16[16] = {0};
        psk16[15] = 0x34;
        CHECK(mesh_expand_psk(psk16, 16, key, &key_len));
        CHECK_EQ(mesh_channel_hash("LongFast", key, key_len), 0x3e);
        CHECK_EQ(mesh_channel_hash("", key, key_len), 0x34);
    }
    /* Empty name and empty key -> 0 */
    CHECK_EQ(mesh_channel_hash("", key, 0), 0);
}

static void test_header(void)
{
    uint8_t out[16];
    static const uint8_t expect[16] = {
        0xFF, 0xFF, 0xFF, 0xFF, 0x78, 0x56, 0x34, 0x12,
        0xDD, 0xCC, 0xBB, 0xAA, 0x63, 0x42, 0x00, 0x78,
    };

    mesh_build_header(out, 0x12345678u, 0xAABBCCDDu, 3, 0x42);
    CHECK(memcmp(out, expect, 16) == 0);

    /* hop_limit 7 -> hop_start 7: flags 0xE7 */
    mesh_build_header(out, 0x12345678u, 0xAABBCCDDu, 7, 0x42);
    CHECK_EQ(out[12], 0xE7);
    /* hop_limit masked to 3 bits */
    mesh_build_header(out, 0x12345678u, 0xAABBCCDDu, 0x0B, 0x42);
    CHECK_EQ(out[12], 0x63);
}

static void test_nonce(void)
{
    uint8_t out[16];
    static const uint8_t expect[16] = {
        0xDD, 0xCC, 0xBB, 0xAA, 0x00, 0x00, 0x00, 0x00,
        0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00, 0x00,
    };

    mesh_build_nonce(out, 0xAABBCCDDu, 0x12345678u);
    CHECK(memcmp(out, expect, 16) == 0);
}

static void test_packet_id(void)
{
    CHECK_EQ(mesh_packet_id_seed(0), 1);
    CHECK_EQ(mesh_packet_id_seed(0x12345678u), 0x12345678u);

    CHECK_EQ(mesh_packet_id_next(0), 1);
    CHECK_EQ(mesh_packet_id_next(5), 6);
    CHECK_EQ(mesh_packet_id_next(0xFFFFFFFEu), 0xFFFFFFFFu);
    CHECK_EQ(mesh_packet_id_next(0xFFFFFFFFu), 1);
}

int main(void)
{
    test_psk_expand();
    test_channel_hash();
    test_header();
    test_nonce();
    test_packet_id();

    if (failures != 0) {
        fprintf(stderr, "test_mesh_format: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_mesh_format: PASS\n");
    return 0;
}
