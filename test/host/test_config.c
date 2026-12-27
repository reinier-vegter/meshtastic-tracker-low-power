#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static void make_valid(tracker_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    strcpy(cfg->channel_name, "test");
    cfg->psk[0] = 0x11;
    cfg->psk_len = 1; /* 1-byte alias is valid */
    cfg->freq_hz = 869525000u;
    cfg->bw_khz = 250.0f;
    cfg->sf = 11;
    cfg->cr = 5;
    cfg->sync_word = 0x2b;
    cfg->preamble_len = 16;
    cfg->tx_power_dbm = 27;
    cfg->hop_limit = 3;
    strcpy(cfg->lora_region, "EU_868");
    cfg->node_num = 0x11223344u;
    strcpy(cfg->long_name, "test-tracker");
    strcpy(cfg->short_name, "BT");
    cfg->interval_default_s = 900;
    cfg->interval_fast_s = 300;
    cfg->move_threshold_m = 100;
    cfg->nodeinfo_heartbeat_s = 86400;
    cfg->charging_enter_mv = 13200;
    cfg->charging_exit_mv = 13000;
    cfg->low_batt_mv = 11890;
    cfg->low_batt_confirm_count = 3;
    cfg->low_batt_confirm_delay_s = 60;
    cfg->ota_window_s = 300;
    cfg->ota_progress_timeout_s = 60;
    cfg->gnss_timeout_s = 60;
    cfg->gnss_cold_timeout_s = 90;
    cfg->gnss_strategy = TRACKER_GNSS_STANDBY;
    cfg->fem = TRACKER_FEM_AUTO;
}

#define EXPECT_INVALID(mutation)                 \
    do {                                         \
        tracker_config_t bad = base;             \
        mutation;                                \
        CHECK(!config_is_valid(&bad));           \
    } while (0)

static int test_invalid_config(void)
{
    tracker_config_t base;
    make_valid(&base);
    CHECK(config_is_valid(&base));

    EXPECT_INVALID(bad.channel_name[0] = '\0');
    EXPECT_INVALID(memset(bad.channel_name, 'A', sizeof(bad.channel_name)));
    EXPECT_INVALID(bad.psk_len = 0);
    EXPECT_INVALID(bad.psk_len = 2);
    EXPECT_INVALID(bad.psk_len = 17);
    EXPECT_INVALID(bad.psk_len = 33);
    EXPECT_INVALID(bad.node_num = 0);
    EXPECT_INVALID(bad.long_name[0] = '\0');
    EXPECT_INVALID(memcpy(bad.short_name, "ABCDE", 5));
    EXPECT_INVALID(bad.freq_hz = 136999999u);
    EXPECT_INVALID(bad.freq_hz = 1020000001u);
    EXPECT_INVALID(bad.bw_khz = 0.0f);
    EXPECT_INVALID(bad.sf = 4);
    EXPECT_INVALID(bad.sf = 13);
    EXPECT_INVALID(bad.cr = 4);
    EXPECT_INVALID(bad.cr = 9);
    EXPECT_INVALID(bad.preamble_len = 0);
    EXPECT_INVALID(bad.tx_power_dbm = -10);
    EXPECT_INVALID(bad.tx_power_dbm = 28);
    EXPECT_INVALID(bad.hop_limit = 0);
    EXPECT_INVALID(bad.hop_limit = 8);
    EXPECT_INVALID(bad.lora_region[0] = '\0');
    EXPECT_INVALID(bad.interval_default_s = 0);
    EXPECT_INVALID(bad.interval_fast_s = 0);
    EXPECT_INVALID(bad.interval_fast_s = 901);
    EXPECT_INVALID(bad.move_threshold_m = 0);
    EXPECT_INVALID(bad.nodeinfo_heartbeat_s = 0);
    EXPECT_INVALID(bad.charging_exit_mv = 13200);
    EXPECT_INVALID(bad.low_batt_mv = 13000);
    EXPECT_INVALID(bad.low_batt_confirm_count = 11);
    EXPECT_INVALID(bad.low_batt_confirm_delay_s = 0);
    EXPECT_INVALID(bad.ota_window_s = 0);
    EXPECT_INVALID(bad.ota_progress_timeout_s = 0);
    EXPECT_INVALID(bad.gnss_timeout_s = 0);
    EXPECT_INVALID(bad.gnss_cold_timeout_s = 0);
    EXPECT_INVALID(bad.gnss_strategy = (tracker_gnss_strategy_t)2);
    EXPECT_INVALID(bad.fem = (tracker_fem_t)3);
    return 0;
}

static int test_psk(void)
{
    uint8_t out[TRACKER_PSK_MAX_LEN];
    uint8_t len = 0;

    /* Hex: 1, 16 and 32 bytes. */
    memset(out, 0xaa, sizeof(out));
    CHECK(config_parse_psk("ab", out, &len) == ESP_OK);
    CHECK(len == 1 && out[0] == 0xab);

    memset(out, 0, sizeof(out));
    CHECK(config_parse_psk("00112233445566778899aabbccddeeff", out, &len) == ESP_OK);
    CHECK(len == 16 && out[0] == 0x00 && out[15] == 0xff);

    const char *hex64 =
        "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
    memset(out, 0, sizeof(out));
    CHECK(config_parse_psk(hex64, out, &len) == ESP_OK);
    CHECK(len == 32 && out[0] == 0x00 && out[16] == 0x00 && out[31] == 0xff);

    /* Base64 (Meshtastic app format): 1, 16 and 32 bytes. */
    memset(out, 0, sizeof(out));
    CHECK(config_parse_psk("AQ==", out, &len) == ESP_OK);
    CHECK(len == 1 && out[0] == 0x01);

    memset(out, 0, sizeof(out));
    CHECK(config_parse_psk("AAECAwQFBgcICQoLDA0ODw==", out, &len) == ESP_OK);
    CHECK(len == 16 && out[0] == 0x00 && out[15] == 0x0f);

    memset(out, 0, sizeof(out));
    CHECK(config_parse_psk("AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8=", out, &len) ==
          ESP_OK);
    CHECK(len == 32 && out[0] == 0x00 && out[15] == 0x0f && out[16] == 0x10 &&
          out[31] == 0x1f);

    /* URL-safe alphabet is accepted too. */
    memset(out, 0, sizeof(out));
    CHECK(config_parse_psk("AAECAwQFBgcICQoLDA0ODw==", out, &len) == ESP_OK);

    CHECK(config_parse_psk(NULL, out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("ab", NULL, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("ab", out, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("", out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("a", out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("abc", out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("zz", out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("0g", out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("00112233445566778899aabbccddee", out, &len) ==
          ESP_ERR_INVALID_ARG); /* 30 digits */
    CHECK(config_parse_psk(
              "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00",
              out, &len) == ESP_ERR_INVALID_ARG); /* 66 digits */
    /* Base64 wrong lengths / padding / alphabet. */
    CHECK(config_parse_psk("AAE=", out, &len) == ESP_ERR_INVALID_ARG);   /* 2 bytes */
    CHECK(config_parse_psk("AAAA", out, &len) == ESP_ERR_INVALID_ARG);   /* 3 bytes */
    CHECK(config_parse_psk("AQ=", out, &len) == ESP_ERR_INVALID_ARG);    /* bad padding */
    CHECK(config_parse_psk("!!!!", out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("====", out, &len) == ESP_ERR_INVALID_ARG);
    CHECK(config_parse_psk("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", out, &len) ==
          ESP_ERR_INVALID_ARG); /* 27 bytes */
    return 0;
}

int main(void)
{
    if (test_invalid_config() != 0) return 1;
    if (test_psk() != 0) return 1;
    printf("config: all checks passed\n");
    return 0;
}
