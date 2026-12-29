#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "battery.h"
#include "battery_math.h"
#include "config.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "gnss.h"
#include "mesh_tx.h"
#include "nvs_flash.h"
#include "ota.h"
#include "radio.h"
#include "schedule.h"
#include "state.h"

static const char *TAG = "tracker";

#define TASK_WDT_TIMEOUT_MS 120000

static bool usb_host_connected(void)
{
    return usb_serial_jtag_is_connected();
}

static void enter_timed_deep_sleep(uint32_t seconds)
{
    g_rtc_state.uptime_s += seconds;
    ESP_LOGI(TAG, "deep sleep for %" PRIu32 " s (uptime=%" PRIu32 " s)", seconds, g_rtc_state.uptime_s);
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
    esp_deep_sleep_start();
}

static void enter_permanent_sleep(void)
{
    ESP_LOGE(TAG, "battery depleted: permanent deep sleep until reset");
    gpio_deep_sleep_hold_en();
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start();
}

void app_main(void)
{
    const esp_app_desc_t *desc = esp_app_get_description();
    ESP_LOGI(TAG, "meshtastic tracker %s", desc->version);

    /* Watchdog covers the main task (subscribed below), the OTA writer and both idle
     * tasks; timeout panics and resets (reset reason is not POWERON/EXT, so no BLE). */
    const esp_task_wdt_config_t twdt_cfg = {
        .timeout_ms = TASK_WDT_TIMEOUT_MS,
        .idle_core_mask = (1u << 0) | (1u << 1),
        .trigger_panic = true,
    };
    if (esp_task_wdt_reconfigure(&twdt_cfg) != ESP_OK) {
        (void)esp_task_wdt_init(&twdt_cfg);
    }
    if (esp_task_wdt_add(NULL) != ESP_OK) {
        ESP_LOGW(TAG, "task watchdog subscription failed");
    }
    esp_task_wdt_reset();

    const esp_reset_reason_t reason = esp_reset_reason();
    const bool deep_sleep_wake = (reason == ESP_RST_DEEPSLEEP);
    const bool cold_boot = ota_cold_boot_allowed();

    /* NVS is only used by ESP-IDF/BLE internals; tracker settings are compiled in
     * from config/tracker_local.h. Never erase NVS on errors. */
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err != ESP_OK) {
        ESP_LOGW(TAG, "NVS init failed: %s (not erasing)", esp_err_to_name(nvs_err));
    }

    state_init(deep_sleep_wake);

    tracker_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    bool cfg_loaded = (config_load(&cfg) == ESP_OK);
    bool cfg_valid = cfg_loaded && config_is_valid(&cfg);
    if (!cfg_valid) {
        ESP_LOGE(TAG, "no valid configuration; transmissions disabled");
    }
    esp_task_wdt_reset();

    const bool battery_enabled = cfg.battery_enabled;
    tracker_battery_t batt;
    memset(&batt, 0, sizeof(batt));
    bool battery_absent = false;
    if (!battery_enabled) {
        g_rtc_state.charging_latched = false;
        g_rtc_state.low_batt_count = 0;
        ESP_LOGI(TAG, "battery sensing disabled");
    } else {
        battery_init(&cfg);
        if (battery_measure(&cfg, &batt) != ESP_OK || !batt.valid) {
            memset(&batt, 0, sizeof(batt));
            ESP_LOGW(TAG, "battery measurement failed; telemetry skipped");
        } else if (cfg.battery_absent_mv != 0 && batt.mv < cfg.battery_absent_mv) {
            battery_absent = true;
            g_rtc_state.charging_latched = false;
            g_rtc_state.low_batt_count = 0;
            ESP_LOGW(TAG, "battery %u mV below %u mV: no battery connected, assuming USB power (staying awake)",
                     batt.mv, cfg.battery_absent_mv);
        } else {
            const uint16_t chg_enter = cfg.charging_enter_mv ? cfg.charging_enter_mv : 4200;
            const uint16_t chg_exit = cfg.charging_exit_mv ? cfg.charging_exit_mv : 4100;
            g_rtc_state.charging_latched = charging_latch_update(
                g_rtc_state.charging_latched, batt.mv, chg_enter, chg_exit);
            ESP_LOGI(TAG, "battery: %u mV (%u%%), charging=%s", batt.mv, batt.percent,
                     g_rtc_state.charging_latched ? "yes" : "no");
        }
    }

    bool normal_cycle = true;
    uint32_t interval_s = cfg_valid ? cfg.interval_default_s : 900;

    /* On a laptop bench there is often no 12 V battery: the divider reads ~0 V
     * and low-battery protection would immediately skip the cycle and sleep
     * (forever after 4 samples), killing the USB console too. A USB host is
     * mains power, so keep the tracker in debug mode while it is connected. */
    const bool usb_debug = usb_host_connected();
    if (usb_debug) {
        ESP_LOGI(TAG, "USB host connected: debug mode (low-battery cutoff and deep sleep disabled)");
    }

    if (batt.valid && !battery_absent) {
        const uint16_t low_mv = cfg.low_batt_mv ? cfg.low_batt_mv : 3100;
        const uint8_t confirm_count = cfg.low_batt_confirm_count;
        const uint16_t confirm_delay_s = cfg.low_batt_confirm_delay_s ? cfg.low_batt_confirm_delay_s : 60;
        tracker_low_batt_action_t action =
            schedule_low_batt_step(batt.mv, low_mv, confirm_count, &g_rtc_state.low_batt_count);
        if (usb_debug && action != TRACKER_LOW_BATT_NONE) {
            ESP_LOGW(TAG, "battery low (%u mV) ignored while USB host connected", batt.mv);
            g_rtc_state.low_batt_count = 0;
            action = TRACKER_LOW_BATT_NONE;
        }

        if (action == TRACKER_LOW_BATT_PERMANENT) {
            /* Defensive: stop/abort any BLE OTA session before cutting peripherals. */
            ota_shutdown_bounded();
            g_rtc_state.gnss_powered_off = true;
            gnss_power_off();
            radio_sleep();
            enter_permanent_sleep();
        } else if (action == TRACKER_LOW_BATT_CONFIRM) {
            normal_cycle = false;
            interval_s = confirm_delay_s;
            ESP_LOGW(TAG, "battery low (%u mV, count=%u); skipping GNSS/TX, re-check in %u s",
                     batt.mv, g_rtc_state.low_batt_count, confirm_delay_s);
        }
    }

    /* Open the OTA window only for a normal cold-boot cycle, never during low-battery confirmation. */
    if (cold_boot && normal_cycle) {
        ota_window_start(&cfg);
    }

    bool have_fix = false;
    tracker_fix_t fix;
    memset(&fix, 0, sizeof(fix));
    bool moved = false;

    if (!normal_cycle) {
        /* Low-battery confirmation wake: skip GNSS/TX; BLE stays off. VGNSS was
         * powered off, so a later recovery wake must use the cold-start timeout. */
        g_rtc_state.gnss_powered_off = true;
        gnss_power_off();
        radio_sleep();
    } else if (!cfg_valid) {
        g_rtc_state.gnss_powered_off = true;
        gnss_power_off();
        radio_sleep();
        interval_s = schedule_interval_s(900, 300, g_rtc_state.charging_latched, false);
    } else {
        gnss_init(&cfg);
        const bool cold_start = cold_boot ||
                                cfg.gnss_strategy == TRACKER_GNSS_POWER_DOWN ||
                                g_rtc_state.gnss_powered_off;
        g_rtc_state.gnss_powered_off = false;
        const uint32_t timeout_ms =
            (uint32_t)(cold_start ? cfg.gnss_cold_timeout_s : cfg.gnss_timeout_s) * 1000u;
        esp_task_wdt_reset();
        have_fix = gnss_acquire_fix(&fix, timeout_ms);
        gnss_sleep(&cfg);
        esp_task_wdt_reset();

        if (have_fix && g_rtc_state.last_pos_valid) {
            moved = schedule_moved(g_rtc_state.last_lat_e7, g_rtc_state.last_lon_e7,
                                   fix.lat_e7, fix.lon_e7, cfg.move_threshold_m);
        }

        const bool nodeinfo_due =
            cold_boot || !g_rtc_state.nodeinfo_sent ||
            (uint32_t)(g_rtc_state.uptime_s - g_rtc_state.nodeinfo_sent_uptime_s) >=
                cfg.nodeinfo_heartbeat_s;

        if (radio_init(&cfg) == ESP_OK) {
            if (nodeinfo_due) {
                if (meshtx_send_nodeinfo(&cfg) == ESP_OK) {
                    g_rtc_state.nodeinfo_sent = true;
                    g_rtc_state.nodeinfo_sent_uptime_s = g_rtc_state.uptime_s;
                } else {
                    ESP_LOGW(TAG, "NodeInfo TX failed");
                }
                esp_task_wdt_reset();
            }

            if (have_fix) {
                if (meshtx_send_position(&cfg, &fix) == ESP_OK) {
                    g_rtc_state.last_lat_e7 = fix.lat_e7;
                    g_rtc_state.last_lon_e7 = fix.lon_e7;
                    g_rtc_state.last_pos_valid = true;
                } else {
                    ESP_LOGW(TAG, "Position TX failed");
                }
                esp_task_wdt_reset();
            } else {
                ESP_LOGW(TAG, "no GNSS fix; position not sent");
            }

            if (batt.valid && !battery_absent) {
                if (meshtx_send_telemetry(&cfg, &batt, have_fix, fix.epoch_s) != ESP_OK) {
                    ESP_LOGW(TAG, "Telemetry TX failed");
                }
                esp_task_wdt_reset();
            }
            radio_sleep();
        } else {
            ESP_LOGE(TAG, "radio init failed; no transmissions");
            radio_sleep();
        }

        ota_confirm_if_pending();

        interval_s = schedule_interval_s(cfg.interval_default_s, cfg.interval_fast_s,
                                         g_rtc_state.charging_latched, moved);

        ESP_LOGI(TAG, "cycle: batt=%s fix=%s moved=%s charging=%s interval=%" PRIu32 " s",
                 battery_absent ? "none" : (batt.valid ? "ok" : (battery_enabled ? "fail" : "off")),
                 have_fix ? "ok" : "none", moved ? "yes" : "no",
                 g_rtc_state.charging_latched ? "yes" : "no", interval_s);
    }

    esp_task_wdt_reset();
    if (ota_window_is_open()) {
        ota_window_process();
    }
    ota_shutdown_bounded();

    if (battery_absent) {
        ESP_LOGI(TAG, "battery absent: holding awake on USB power");
        for (;;) {
            esp_task_wdt_reset();
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
    if (usb_host_connected()) {
        ESP_LOGI(TAG, "USB host connected; holding awake with console active (next interval %" PRIu32 " s)",
                 interval_s);
        while (usb_host_connected()) {
            esp_task_wdt_reset();
            vTaskDelay(pdMS_TO_TICKS(250));
        }
        ESP_LOGI(TAG, "USB host disconnected; sleeping for %" PRIu32 " s", interval_s);
    }

    enter_timed_deep_sleep(interval_s);
}
