#include "config.h"
#include "board.h"
#include "battery_math.h"
#include "battery_profile.h"
#include "tracker_local.h"
#include "esp_log.h"
#include "string.h"

#ifndef TRACKER_BATTERY_TYPE
#error "Define TRACKER_BATTERY_TYPE in config/tracker_local.h (e.g. \"liion_usb\")"
#endif
#if defined(TRACKER_BATTERY_ENABLE)
#error "TRACKER_BATTERY_ENABLE was replaced by TRACKER_BATTERY_TYPE (use \"none\" for no battery)"
#endif
#if defined(TRACKER_BATTERY_LOW_BATT_MV)
#error "TRACKER_BATTERY_LOW_BATT_MV was replaced by TRACKER_BATTERY_LOW_BATT_PCT or the profile default"
#endif

static const char *TAG = "config";

static bool battery_derive_thresholds(tracker_config_t *cfg)
{
    if (cfg->battery_low_batt_pct > 95) {
        ESP_LOGE(TAG, "battery cutoff percent %u out of range (0-95)",
                 (unsigned)cfg->battery_low_batt_pct);
        return false;
    }
    if (cfg->ocv_points < 2 || cfg->ocv_points > TRACKER_OCV_POINTS_MAX) {
        ESP_LOGE(TAG, "battery OCV table has invalid point count %u", (unsigned)cfg->ocv_points);
        return false;
    }
    for (uint8_t i = 1; i < cfg->ocv_points; i++) {
        if (cfg->ocv_mv[i - 1] <= cfg->ocv_mv[i]) {
            ESP_LOGE(TAG, "battery OCV table must be strictly descending");
            return false;
        }
    }
    uint16_t cutoff = 0;
    uint16_t recovery = 0;
    if (!battery_ocv_mv_for_pct(cfg->battery_low_batt_pct, cfg->ocv_mv, cfg->ocv_points,
                                &cutoff) ||
        !battery_ocv_mv_for_pct(
            (uint8_t)(cfg->battery_low_batt_pct + cfg->low_batt_recovery_delta_pct), cfg->ocv_mv,
            cfg->ocv_points, &recovery)) {
        ESP_LOGE(TAG, "cannot derive battery thresholds from OCV table");
        return false;
    }
    if (cutoff == 0 || recovery <= cutoff) {
        ESP_LOGE(TAG, "invalid derived battery thresholds (%u/%u mV)", (unsigned)cutoff,
                 (unsigned)recovery);
        return false;
    }
    cfg->low_batt_mv = cutoff;
    cfg->low_batt_recovery_mv = recovery;
    return true;
}

static void copy_str(char *dst, size_t cap, const char *src)
{
    if (!src || cap == 0) {
        return;
    }
    const size_t len = strlen(src);
    if (len >= cap) {
        dst[0] = '\0'; /* too long: leave config invalid */
        return;
    }
    memcpy(dst, src, len + 1);
}

static tracker_gnss_strategy_t map_gnss_strategy(const char *s)
{
    if (strcmp(s, "standby") == 0) {
        return TRACKER_GNSS_STANDBY;
    }
    if (strcmp(s, "power_down") == 0) {
        return TRACKER_GNSS_POWER_DOWN;
    }
    return (tracker_gnss_strategy_t)0xFF;
}

static tracker_fem_t map_fem(const char *s)
{
    if (strcmp(s, "auto") == 0) {
        return TRACKER_FEM_AUTO;
    }
    if (strcmp(s, "gc1109") == 0) {
        return TRACKER_FEM_GC1109;
    }
    if (strcmp(s, "kct8103l") == 0) {
        return TRACKER_FEM_KCT8103L;
    }
    return (tracker_fem_t)0xFF;
}

esp_err_t config_load(tracker_config_t *cfg)
{
    if (!cfg) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(cfg, 0, sizeof(*cfg));

    copy_str(cfg->channel_name, sizeof(cfg->channel_name), TRACKER_CHANNEL_NAME);
    esp_err_t psk_err = config_parse_psk(TRACKER_CHANNEL_PSK, cfg->psk, &cfg->psk_len);

    cfg->freq_hz = (uint32_t)((uint64_t)(TRACKER_FREQ_KHZ) * 1000ULL);
    cfg->bw_khz = (float)(TRACKER_BW_KHZ);
    cfg->sf = (uint8_t)(TRACKER_SF);
    cfg->cr = (uint8_t)(TRACKER_CR);
    cfg->sync_word = (uint8_t)(TRACKER_SYNC_WORD);
    cfg->preamble_len = (uint16_t)(TRACKER_PREAMBLE);
    cfg->tx_power_dbm = (int8_t)(TRACKER_TX_POWER_DBM);
    cfg->hop_limit = (uint8_t)(TRACKER_HOP_LIMIT);
    copy_str(cfg->lora_region, sizeof(cfg->lora_region), TRACKER_LORA_REGION);

    cfg->node_num = (uint32_t)(TRACKER_NODE_NUM);
    copy_str(cfg->long_name, sizeof(cfg->long_name), TRACKER_LONG_NAME);
    copy_str(cfg->short_name, sizeof(cfg->short_name), TRACKER_SHORT_NAME);

    cfg->interval_default_s = (uint32_t)(TRACKER_INTERVAL_DEFAULT_S);
    cfg->interval_fast_s = (uint32_t)(TRACKER_INTERVAL_FAST_S);
    cfg->move_threshold_m = (uint32_t)(TRACKER_MOVE_THRESHOLD_M);
    cfg->nodeinfo_heartbeat_s = (uint32_t)(TRACKER_NODEINFO_HEARTBEAT_S);

    esp_err_t battery_err = ESP_OK;
    tracker_battery_profile_t battery_profile;
    if (!battery_profile_load(TRACKER_BATTERY_TYPE, &battery_profile)) {
        ESP_LOGE(TAG, "unknown TRACKER_BATTERY_TYPE '%s'", TRACKER_BATTERY_TYPE);
        cfg->battery_enabled = false;
        battery_err = ESP_ERR_INVALID_ARG;
    } else {
        const tracker_board_t *board = board_current();
        cfg->battery_enabled = battery_profile.enabled;
        if (cfg->battery_enabled && board->battery.kind != TRACKER_BATTERY_KIND_ADC) {
            ESP_LOGE(TAG, "board '%s' has no supported battery ADC; select TRACKER_BATTERY_TYPE \"none\"",
                     board->id);
            cfg->battery_enabled = false;
            battery_err = ESP_ERR_INVALID_ARG;
        } else if (cfg->battery_enabled) {
            if (battery_profile.explicit_wiring) {
                cfg->battery_adc_unit = 0;
                cfg->battery_gpio = battery_profile.gpio;
                cfg->battery_adc_channel = battery_profile.adc_channel;
                cfg->battery_ctrl_gpio = battery_profile.ctrl_gpio;
                cfg->battery_ctrl_active_high = battery_profile.ctrl_active_high;
                cfg->battery_ctrl_pullup = false;
                cfg->battery_adc_atten_db = battery_profile.adc_atten_db;
                cfg->battery_adc_multiplier = battery_profile.adc_multiplier;
                cfg->ocv_points = battery_profile.ocv_points;
                memcpy(cfg->ocv_mv, battery_profile.ocv_mv, sizeof(battery_profile.ocv_mv));
                cfg->battery_absent_mv = battery_profile.absent_mv;
            } else {
                /* Board sensing wiring, profile chemistry/policy, reviewed board pack curve. */
                cfg->battery_adc_unit = board->battery.adc_unit;
                cfg->battery_gpio = board->battery.gpio;
                cfg->battery_adc_channel = board->battery.adc_channel;
                cfg->battery_ctrl_gpio = board->battery.ctrl_pin;
                cfg->battery_ctrl_active_high = board->battery.ctrl_active_high;
                cfg->battery_ctrl_pullup = board->battery.ctrl_pullup;
                cfg->battery_adc_atten_db = board->battery.atten_db;
                cfg->battery_adc_multiplier = board->battery.multiplier;
                if (board->battery.has_custom_ocv) {
                    cfg->ocv_points = 11;
                    memcpy(cfg->ocv_mv, board->battery.ocv_mv, sizeof(board->battery.ocv_mv));
                    cfg->battery_absent_mv = board->battery.absent_mv;
                } else {
                    cfg->ocv_points = battery_profile.ocv_points;
                    memcpy(cfg->ocv_mv, battery_profile.ocv_mv, sizeof(battery_profile.ocv_mv));
                    cfg->battery_absent_mv = battery_profile.absent_mv;
                }
            }
            cfg->charging_enter_mv = battery_profile.charging_enter_mv;
            cfg->charging_exit_mv = battery_profile.charging_exit_mv;
            cfg->battery_low_batt_pct = battery_profile.low_batt_pct;
            cfg->low_batt_recovery_delta_pct = battery_profile.low_batt_recovery_delta_pct;
            cfg->low_batt_hard_off = battery_profile.low_batt_hard_off;
            cfg->low_batt_recheck_s = battery_profile.low_batt_recheck_s;
            cfg->low_batt_confirm_count = battery_profile.low_batt_confirm_count;
            cfg->low_batt_confirm_delay_s = battery_profile.low_batt_confirm_delay_s;

        /* Optional advanced overrides; normally unset in tracker_local.h. */
#ifdef TRACKER_BATTERY_GPIO
            cfg->battery_gpio = (uint8_t)(TRACKER_BATTERY_GPIO);
#endif
#ifdef TRACKER_BATTERY_ADC_UNIT
            cfg->battery_adc_unit = (uint8_t)(TRACKER_BATTERY_ADC_UNIT);
#endif
#ifdef TRACKER_BATTERY_ADC_CHANNEL
            cfg->battery_adc_channel = (uint8_t)(TRACKER_BATTERY_ADC_CHANNEL);
#endif
#ifdef TRACKER_BATTERY_CTRL_GPIO
            cfg->battery_ctrl_gpio = (int8_t)(TRACKER_BATTERY_CTRL_GPIO);
#endif
#ifdef TRACKER_BATTERY_CTRL_ACTIVE_HIGH
            cfg->battery_ctrl_active_high = (TRACKER_BATTERY_CTRL_ACTIVE_HIGH != 0);
#endif
#ifdef TRACKER_BATTERY_CTRL_PULLUP
            cfg->battery_ctrl_pullup = (TRACKER_BATTERY_CTRL_PULLUP != 0);
#endif
#ifdef TRACKER_BATTERY_ADC_ATTEN_DB
            cfg->battery_adc_atten_db = (float)(TRACKER_BATTERY_ADC_ATTEN_DB);
#endif
#ifdef TRACKER_BATTERY_ADC_MULTIPLIER
            cfg->battery_adc_multiplier = (float)(TRACKER_BATTERY_ADC_MULTIPLIER);
#endif
#if defined(TRACKER_BATTERY_OCV_POINTS) && !defined(TRACKER_BATTERY_OCV_MV)
#error "TRACKER_BATTERY_OCV_POINTS requires TRACKER_BATTERY_OCV_MV"
#elif defined(TRACKER_BATTERY_OCV_MV) && !defined(TRACKER_BATTERY_OCV_POINTS)
#error "TRACKER_BATTERY_OCV_MV requires TRACKER_BATTERY_OCV_POINTS"
#elif defined(TRACKER_BATTERY_OCV_POINTS)
#if TRACKER_BATTERY_OCV_POINTS > TRACKER_OCV_POINTS_MAX
#error "TRACKER_BATTERY_OCV_POINTS exceeds TRACKER_OCV_POINTS_MAX"
#endif
        static const uint16_t battery_ocv_override[TRACKER_BATTERY_OCV_POINTS] = {
            TRACKER_BATTERY_OCV_MV
        };
        cfg->ocv_points = (uint8_t)(TRACKER_BATTERY_OCV_POINTS);
        memcpy(cfg->ocv_mv, battery_ocv_override, sizeof(battery_ocv_override));
#endif
#ifdef TRACKER_BATTERY_CHARGING_ENTER_MV
        cfg->charging_enter_mv = (uint16_t)(TRACKER_BATTERY_CHARGING_ENTER_MV);
#endif
#ifdef TRACKER_BATTERY_CHARGING_EXIT_MV
        cfg->charging_exit_mv = (uint16_t)(TRACKER_BATTERY_CHARGING_EXIT_MV);
#endif
#ifdef TRACKER_BATTERY_ABSENT_MV
        cfg->battery_absent_mv = (uint16_t)(TRACKER_BATTERY_ABSENT_MV);
#endif
#ifdef TRACKER_BATTERY_LOW_BATT_PCT
        cfg->battery_low_batt_pct = (uint8_t)(TRACKER_BATTERY_LOW_BATT_PCT);
#endif
#ifdef TRACKER_BATTERY_HARD_OFF
        cfg->low_batt_hard_off = (TRACKER_BATTERY_HARD_OFF != 0);
#endif
#ifdef TRACKER_BATTERY_RECHECK_S
        cfg->low_batt_recheck_s = (uint32_t)(TRACKER_BATTERY_RECHECK_S);
#endif
#ifdef TRACKER_BATTERY_LOW_BATT_CONFIRM_COUNT
        cfg->low_batt_confirm_count = (uint8_t)(TRACKER_BATTERY_LOW_BATT_CONFIRM_COUNT);
#endif
#ifdef TRACKER_BATTERY_LOW_BATT_CONFIRM_DELAY_S
        cfg->low_batt_confirm_delay_s = (uint16_t)(TRACKER_BATTERY_LOW_BATT_CONFIRM_DELAY_S);
#endif
        }

        cfg->battery_charging_detect =
            (cfg->charging_enter_mv != 0 || cfg->charging_exit_mv != 0);
        if (cfg->battery_enabled && !battery_derive_thresholds(cfg)) {
            cfg->battery_enabled = false;
            battery_err = ESP_ERR_INVALID_ARG;
        }
    }

    cfg->ota_window_s = (uint16_t)(TRACKER_OTA_WINDOW_S);
    cfg->ota_progress_timeout_s = (uint16_t)(TRACKER_OTA_PROGRESS_TIMEOUT_S);
    cfg->ota_passkey = (uint32_t)(TRACKER_OTA_PASSKEY);

    cfg->gnss_timeout_s = (uint16_t)(TRACKER_GNSS_TIMEOUT_S);
    cfg->gnss_cold_timeout_s = (uint16_t)(TRACKER_GNSS_COLD_TIMEOUT_S);
    cfg->gnss_strategy_fast = map_gnss_strategy(TRACKER_GNSS_STRATEGY_FAST);
    cfg->gnss_strategy_slow = map_gnss_strategy(TRACKER_GNSS_STRATEGY_SLOW);
    cfg->fem = map_fem(TRACKER_FEM);

    if (psk_err != ESP_OK) {
        ESP_LOGE(TAG, "invalid TRACKER_CHANNEL_PSK (expected hex 2/32/64 digits or base64 1/16/32 bytes)");
        return psk_err;
    }
    if (battery_err != ESP_OK) {
        return battery_err;
    }
    ESP_LOGI(TAG, "configuration loaded from compiled config");
    return ESP_OK;
}

static bool valid_str(const char *s, size_t buf_size)
{
    if (s == NULL || buf_size == 0) {
        return false;
    }
    size_t len = 0;
    while (len < buf_size && s[len] != '\0') {
        len++;
    }
    return len > 0 && len < buf_size;
}

bool config_is_valid(const tracker_config_t *cfg)
{
    if (!cfg) {
        return false;
    }

    if (!valid_str(cfg->channel_name, sizeof(cfg->channel_name))) {
        return false;
    }
    if (cfg->psk_len != 1 && cfg->psk_len != 16 && cfg->psk_len != 32) {
        return false;
    }
    if (cfg->node_num == 0) {
        return false;
    }
    if (!valid_str(cfg->long_name, sizeof(cfg->long_name)) ||
        !valid_str(cfg->short_name, sizeof(cfg->short_name))) {
        return false;
    }

    if (cfg->freq_hz < 137000000u || cfg->freq_hz > 1020000000u) {
        return false;
    }
    if (!(cfg->bw_khz > 0.0f)) {
        return false;
    }
    if (cfg->sf < 5 || cfg->sf > 12) {
        return false;
    }
    if (cfg->cr < 5 || cfg->cr > 8) {
        return false;
    }
    /* sync_word is uint8_t, inherently within 0..255. */
    if (cfg->preamble_len < 1) {
        return false;
    }
    if (cfg->tx_power_dbm < -9 || cfg->tx_power_dbm > 27) {
        return false;
    }
    if (cfg->hop_limit < 1 || cfg->hop_limit > 7) {
        return false;
    }
    if (!valid_str(cfg->lora_region, sizeof(cfg->lora_region))) {
        return false;
    }

    if (cfg->interval_default_s == 0 || cfg->interval_fast_s == 0 ||
        cfg->interval_fast_s > cfg->interval_default_s) {
        return false;
    }
    if (cfg->move_threshold_m == 0) {
        return false;
    }
    if (cfg->nodeinfo_heartbeat_s == 0) {
        return false;
    }

    if (cfg->battery_enabled) {
        if (cfg->battery_gpio > 48) {
            return false;
        }
        if (cfg->battery_adc_unit > 1) {
            return false;
        }
        if (cfg->battery_adc_channel > 9) {
            return false;
        }
        if (cfg->battery_ctrl_gpio < -1 || cfg->battery_ctrl_gpio > 48) {
            return false;
        }
        if (cfg->battery_adc_atten_db != 0.0f && cfg->battery_adc_atten_db != 2.5f &&
            cfg->battery_adc_atten_db != 6.0f && cfg->battery_adc_atten_db != 12.0f) {
            return false;
        }
        if (!(cfg->battery_adc_multiplier > 0.0f)) {
            return false;
        }
        if (cfg->ocv_points < 2 || cfg->ocv_points > TRACKER_OCV_POINTS_MAX) {
            return false;
        }
        for (uint8_t i = 1; i < cfg->ocv_points; i++) {
            if (cfg->ocv_mv[i - 1] <= cfg->ocv_mv[i]) {
                return false;
            }
        }
        if (cfg->battery_low_batt_pct > 95) {
            return false;
        }
        if (cfg->low_batt_mv == 0 || cfg->low_batt_recovery_mv <= cfg->low_batt_mv) {
            return false;
        }
        if (cfg->battery_charging_detect) {
            if (cfg->charging_enter_mv == 0 || cfg->charging_exit_mv == 0 ||
                cfg->charging_exit_mv >= cfg->charging_enter_mv ||
                cfg->charging_exit_mv <= cfg->low_batt_recovery_mv) {
                return false;
            }
        } else if (cfg->charging_enter_mv != 0 || cfg->charging_exit_mv != 0) {
            return false;
        }
        if (cfg->battery_absent_mv != 0 && cfg->battery_absent_mv >= cfg->low_batt_mv) {
            return false;
        }
        if (cfg->low_batt_confirm_count > 10) {
            return false;
        }
        if (cfg->low_batt_confirm_delay_s == 0 || cfg->low_batt_recheck_s == 0) {
            return false;
        }
    }
    if (cfg->ota_window_s == 0 || cfg->ota_progress_timeout_s == 0) {
        return false;
    }
    if (cfg->gnss_timeout_s == 0 || cfg->gnss_cold_timeout_s == 0) {
        return false;
    }
    if ((cfg->gnss_strategy_fast != TRACKER_GNSS_STANDBY &&
         cfg->gnss_strategy_fast != TRACKER_GNSS_POWER_DOWN) ||
        (cfg->gnss_strategy_slow != TRACKER_GNSS_STANDBY &&
         cfg->gnss_strategy_slow != TRACKER_GNSS_POWER_DOWN)) {
        return false;
    }
    if (cfg->fem != TRACKER_FEM_AUTO && cfg->fem != TRACKER_FEM_GC1109 &&
        cfg->fem != TRACKER_FEM_KCT8103L) {
        return false;
    }

    return true;
}

bool config_ota_passkey_valid(uint32_t passkey)
{
    return passkey >= 100000u && passkey <= 999999u;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int b64_value(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (c == '+' || c == '-') {
        return 62;
    }
    if (c == '/' || c == '_') {
        return 63;
    }
    return -1;
}

esp_err_t config_parse_psk(const char *text, uint8_t out[TRACKER_PSK_MAX_LEN], uint8_t *out_len)
{
    if (!text || !out || !out_len) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_len = 0;

    const size_t text_len = strlen(text);
    if (text_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Hex form: 2, 32 or 64 hex digits (1, 16 or 32 bytes). */
    if (text_len == 2 || text_len == 32 || text_len == 64) {
        bool all_hex = true;
        for (size_t i = 0; i < text_len; i++) {
            if (hex_nibble(text[i]) < 0) {
                all_hex = false;
                break;
            }
        }
        if (all_hex) {
            uint8_t buf[TRACKER_PSK_MAX_LEN];
            const size_t nbytes = text_len / 2;
            for (size_t i = 0; i < nbytes; i++) {
                buf[i] = (uint8_t)((hex_nibble(text[2 * i]) << 4) |
                                   hex_nibble(text[2 * i + 1]));
            }
            memcpy(out, buf, nbytes);
            *out_len = (uint8_t)nbytes;
            return ESP_OK;
        }
    }

    /* Base64 form as shown by Meshtastic (standard alphabet, padded, optional
     * URL-safe alphabet); decoded length must be 1, 16 or 32 bytes. */
    if (text_len > 44 || (text_len % 4) != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    size_t effective = text_len;
    size_t pad = 0;
    while (effective > 0 && text[effective - 1] == '=' && pad < 2) {
        effective--;
        pad++;
    }
    if (effective == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if ((pad == 1 && (effective % 4) != 3) || (pad == 2 && (effective % 4) != 2)) {
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t buf[40]; /* max 33 bytes from 44 base64 chars */
    size_t nbytes = 0;
    for (size_t i = 0; i < effective; i += 4) {
        const size_t chunk = (effective - i) < 4 ? (effective - i) : 4;
        int v[4] = {0, 0, 0, 0};
        for (size_t j = 0; j < chunk; j++) {
            v[j] = b64_value(text[i + j]);
            if (v[j] < 0) {
                return ESP_ERR_INVALID_ARG;
            }
        }
        if (nbytes + 3 > sizeof(buf)) {
            return ESP_ERR_INVALID_ARG;
        }
        buf[nbytes++] = (uint8_t)((v[0] << 2) | (v[1] >> 4));
        if (chunk > 2) {
            buf[nbytes++] = (uint8_t)(((v[1] & 0x0f) << 4) | (v[2] >> 2));
        }
        if (chunk > 3) {
            buf[nbytes++] = (uint8_t)(((v[2] & 0x03) << 6) | v[3]);
        }
    }

    if (nbytes != 1 && nbytes != 16 && nbytes != 32) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(out, buf, nbytes);
    *out_len = (uint8_t)nbytes;
    return ESP_OK;
}
