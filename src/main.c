#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "battery.h"
#include "battery_math.h"
#include "board.h"
#include "board_power.h"
#include "config.h"
#include "driver/gpio.h"
#include "sdkconfig.h"
#include "soc/soc_caps.h"
#if defined(SOC_USB_SERIAL_JTAG_SUPPORTED) && SOC_USB_SERIAL_JTAG_SUPPORTED
#include "driver/usb_serial_jtag.h"
#endif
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
#if defined(CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG) && \
    defined(SOC_USB_SERIAL_JTAG_SUPPORTED) && SOC_USB_SERIAL_JTAG_SUPPORTED
    return usb_serial_jtag_is_connected();
#else
    return false;
#endif
}

static void enter_timed_deep_sleep(uint32_t seconds)
{
    g_rtc_state.uptime_s += seconds;
    ESP_LOGI(TAG, "deep sleep for %" PRIu32 " s (uptime=%" PRIu32 " s)", seconds, g_rtc_state.uptime_s);
    board_power_sleep();
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
    esp_deep_sleep_start();
}

static void enter_permanent_sleep(void)
{
    ESP_LOGE(TAG, "battery depleted: permanent deep sleep until reset");
    board_power_sleep();
    gpio_deep_sleep_hold_en();
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_deep_sleep_start();
}

void app_main(void)
{
    const esp_app_desc_t *desc = esp_app_get_description();
    ESP_LOGI(TAG, "meshtastic tracker %s (board %s)", desc->version, board_current()->id);

    /* Watchdog covers the main task (subscribed below), the OTA writer and all idle
     * tasks; timeout panics and resets (reset reason is not POWERON/EXT, so no BLE). */
    const esp_task_wdt_config_t twdt_cfg = {
        .timeout_ms = TASK_WDT_TIMEOUT_MS,
        .idle_core_mask = (uint32_t)((1u << SOC_CPU_CORES_NUM) - 1u),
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
    board_power_init();
    esp_task_wdt_reset();

    const bool battery_enabled = cfg.battery_enabled;
    tracker_battery_t batt;
    memset(&batt, 0, sizeof(batt));
    bool battery_absent = false;
    bool normal_cycle = true;
    uint32_t interval_s = cfg_valid ? cfg.interval_default_s : 900;

    /* On a laptop bench there is often no 12 V battery: the divider reads ~0 V
     * and low-battery protection would sleep and kill the USB console. A USB
     * host is mains power, so keep debug mode while it is connected. */
    const bool usb_debug = usb_host_connected();

    if (!battery_enabled) {
        g_rtc_state.charging_latched = false;
        g_rtc_state.low_batt_count = 0;
        ESP_LOGI(TAG, "battery sensing disabled");
    } else {
        battery_init(&cfg);
        const bool measured = (battery_measure(&cfg, &batt) == ESP_OK && batt.valid);
        if (usb_debug) {
            /* PC USB host explicitly overrides low-battery protection and clears
             * confirmation/hibernation so the console stays available. */
            g_rtc_state.low_batt_count = 0;
        }
        if (!measured) {
            memset(&batt, 0, sizeof(batt));
            ESP_LOGW(TAG, "battery measurement failed; telemetry skipped");
            if (!usb_debug) {
                if (schedule_low_batt_is_hibernating(g_rtc_state.low_batt_count)) {
                    normal_cycle = false;
                    interval_s = cfg.low_batt_recheck_s;
                    ESP_LOGW(TAG, "battery measurement failed while hibernating; recheck in %" PRIu32 " s",
                             interval_s);
                } else if (g_rtc_state.low_batt_count > 0) {
                    normal_cycle = false;
                    interval_s = cfg.low_batt_confirm_delay_s;
                    ESP_LOGW(TAG, "battery measurement failed during low-battery confirmation; re-check in %u s",
                             (unsigned)cfg.low_batt_confirm_delay_s);
                }
            }
        } else if (cfg.battery_absent_mv != 0 && batt.mv < cfg.battery_absent_mv) {
            battery_absent = true;
            g_rtc_state.charging_latched = false;
            g_rtc_state.low_batt_count = 0;
            ESP_LOGW(TAG, "battery %u mV below %u mV: no battery detected (skipping telemetry and protection)",
                     batt.mv, cfg.battery_absent_mv);
        } else {
            if (cfg.battery_charging_detect) {
                g_rtc_state.charging_latched = charging_latch_update(
                    g_rtc_state.charging_latched, batt.mv,
                    cfg.charging_enter_mv, cfg.charging_exit_mv);
            } else {
                g_rtc_state.charging_latched = false;
            }
            ESP_LOGI(TAG, "battery: %u mV (%u%%), charging=%s", batt.mv, batt.percent,
                     g_rtc_state.charging_latched ? "yes" : "no");

            if (!usb_debug) {
                if (schedule_low_batt_is_hibernating(g_rtc_state.low_batt_count)) {
                    const tracker_low_batt_hibernate_action_t hact =
                        schedule_low_batt_hibernate_step(batt.mv, cfg.low_batt_recovery_mv,
                                                         &g_rtc_state.low_batt_count);
                    if (hact == TRACKER_LOW_BATT_HIBERNATE_RECOVER) {
                        ESP_LOGI(TAG, "battery recovered (%u mV >= %u mV); resuming normal cycle",
                                 batt.mv, cfg.low_batt_recovery_mv);
                    } else {
                        normal_cycle = false;
                        interval_s = cfg.low_batt_recheck_s;
                        ESP_LOGW(TAG, "battery low (%u mV < %u mV recovery); hibernating, recheck in %" PRIu32 " s",
                                 batt.mv, cfg.low_batt_recovery_mv, interval_s);
                    }
                } else {
                    const tracker_low_batt_action_t action = schedule_low_batt_step(
                        batt.mv, cfg.low_batt_mv, cfg.low_batt_confirm_count,
                        &g_rtc_state.low_batt_count);
                    if (action == TRACKER_LOW_BATT_PERMANENT) {
                        if (cfg.low_batt_hard_off) {
                            /* Defensive: stop/abort any BLE OTA session before cutting peripherals. */
                            ota_shutdown_bounded();
                            g_rtc_state.gnss_powered_off = true;
                            gnss_power_off();
                            radio_sleep();
                            enter_permanent_sleep();
                        } else {
                            schedule_low_batt_set_hibernating(&g_rtc_state.low_batt_count);
                            normal_cycle = false;
                            interval_s = cfg.low_batt_recheck_s;
                            ESP_LOGW(TAG, "battery confirmed low (%u mV); hibernating, recheck in %" PRIu32 " s",
                                     batt.mv, interval_s);
                        }
                    } else if (action == TRACKER_LOW_BATT_CONFIRM) {
                        normal_cycle = false;
                        interval_s = cfg.low_batt_confirm_delay_s;
                        ESP_LOGW(TAG, "battery low (%u mV, count=%u); skipping GNSS/TX, re-check in %u s",
                                 batt.mv, g_rtc_state.low_batt_count,
                                 (unsigned)cfg.low_batt_confirm_delay_s);
                    }
                }
            }
        }
    }
    if (usb_debug) {
        ESP_LOGI(TAG, "USB host connected: debug mode (low-battery cutoff and deep sleep disabled)");
    }

    /* Open the OTA window only for a normal cold-boot cycle, never during low-battery confirmation/hibernation. */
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
        const bool cold_start = cold_boot || g_rtc_state.gnss_powered_off;
        gnss_init(cold_start);
        g_rtc_state.gnss_powered_off = false;
        const uint32_t timeout_ms =
            (uint32_t)(cold_start ? cfg.gnss_cold_timeout_s : cfg.gnss_timeout_s) * 1000u;
        esp_task_wdt_reset();
        have_fix = gnss_acquire_fix(&fix, timeout_ms);
        esp_task_wdt_reset();

        if (have_fix && g_rtc_state.last_pos_valid) {
            moved = schedule_moved(g_rtc_state.last_lat_e7, g_rtc_state.last_lon_e7,
                                   fix.lat_e7, fix.lon_e7, cfg.move_threshold_m);
        }

        const bool fast_hold = schedule_fast_hold_update(
            g_rtc_state.charging_latched, moved, g_rtc_state.uptime_s,
            &g_rtc_state.fast_hold_until_s);
        const bool fast_cycle = g_rtc_state.charging_latched || moved || fast_hold;
        interval_s = schedule_interval_s(cfg.interval_default_s, cfg.interval_fast_s,
                                         g_rtc_state.charging_latched, moved || fast_hold);
        const tracker_gnss_strategy_t sleep_strategy =
            fast_cycle ? cfg.gnss_strategy_fast : cfg.gnss_strategy_slow;
        gnss_sleep(sleep_strategy);
        g_rtc_state.gnss_powered_off = (sleep_strategy == TRACKER_GNSS_POWER_DOWN);
        esp_task_wdt_reset();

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
                if (meshtx_send_telemetry(&cfg, &batt, have_fix, fix.epoch_s,
                                          g_rtc_state.uptime_s) != ESP_OK) {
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

        ESP_LOGI(TAG, "cycle: batt=%s fix=%s moved=%s charging=%s hold=%s interval=%" PRIu32 " s",
                 battery_absent ? "none" : (batt.valid ? "ok" : (battery_enabled ? "fail" : "off")),
                 have_fix ? "ok" : "none", moved ? "yes" : "no",
                 g_rtc_state.charging_latched ? "yes" : "no", fast_hold ? "yes" : "no",
                 interval_s);
    }

    esp_task_wdt_reset();
    if (ota_window_is_open()) {
        ota_window_process();
    }
    ota_shutdown_bounded();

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
