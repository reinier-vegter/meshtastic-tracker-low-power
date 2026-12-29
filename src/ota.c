#include "ota.h"
#include "ota_window.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "ble_ota.h"
#include "esp_bt.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "nimble/nimble_port.h"

/* Adapted from Espressif examples/bluetooth/ble_ota/main/app_main.c (Apache-2.0). */

static const char *TAG = "ota";

#define OTA_RINGBUF_SIZE 16384u
#define OTA_WRITER_STACK 8192u
#define OTA_WRITER_PRIO 5
#define OTA_ENQUEUE_TIMEOUT_MS 100u
#define OTA_RX_WAIT_MS 200u
#define OTA_DEFAULT_WINDOW_S 300u
#define OTA_CONNECTED_EXTENSION_S 600u
#define OTA_DEFAULT_PROGRESS_TIMEOUT_S 60u
#define OTA_WRITER_STOP_TIMEOUT_MS 5000u
#define OTA_BLE_TEARDOWN_TIMEOUT_MS 10000u
#define OTA_STOP_TASK_STACK 6144u
#define OTA_STOP_TASK_PRIO 5

/* Required non-static symbol referenced by espressif/ble_ota (nimble_ota.c, stop cmd). */
SemaphoreHandle_t notify_sem = NULL;

typedef struct {
    esp_ota_handle_t handle;
    bool handle_active;
    const esp_partition_t *part;
    uint32_t recv_len;
    uint32_t fw_len;
} ota_writer_state_t;

typedef struct {
    volatile bool done;
    int stop_rc;
    esp_err_t deinit_rc;
} ota_stop_ctx_t;

static volatile bool s_window_open;
static volatile bool s_stopping;
static volatile bool s_writer_exited;
static volatile bool s_session_active;
static volatile bool s_session_error;
static volatile bool s_drop_session;
static volatile uint32_t s_last_activity_ms;
static volatile uint32_t s_drop_fw_len;

static bool s_start_attempted;
static bool s_host_started;
static uint32_t s_window_s;
static uint32_t s_progress_timeout_s;
static uint32_t s_start_ms;
static RingbufHandle_t s_ringbuf;
static TaskHandle_t s_writer_task;
static ota_stop_ctx_t s_stop_ctx;

static void ota_recv_cb(uint8_t *buf, uint32_t length);
static void ota_writer_task(void *arg);

static uint32_t ota_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static const char *reset_reason_str(esp_reset_reason_t reason)
{
    switch (reason) {
    case ESP_RST_POWERON:
        return "POWERON";
    case ESP_RST_EXT:
        return "EXT";
    case ESP_RST_SW:
        return "SW";
    case ESP_RST_PANIC:
        return "PANIC";
    case ESP_RST_INT_WDT:
        return "INT_WDT";
    case ESP_RST_TASK_WDT:
        return "TASK_WDT";
    case ESP_RST_WDT:
        return "WDT";
    case ESP_RST_DEEPSLEEP:
        return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:
        return "BROWNOUT";
    case ESP_RST_SDIO:
        return "SDIO";
    case ESP_RST_USB:
        return "USB";
    case ESP_RST_JTAG:
        return "JTAG";
    case ESP_RST_EFUSE:
        return "EFUSE";
    case ESP_RST_PWR_GLITCH:
        return "PWR_GLITCH";
    case ESP_RST_CPU_LOCKUP:
        return "CPU_LOCKUP";
    default:
        return "UNKNOWN";
    }
}

bool ota_cold_boot_allowed(void)
{
    const esp_reset_reason_t reason = esp_reset_reason();
    const bool allowed = (reason == ESP_RST_POWERON) || (reason == ESP_RST_EXT);
    ESP_LOGI(TAG, "reset reason %s (%d), cold-boot BLE OTA %s",
             reset_reason_str(reason), (int)reason, allowed ? "allowed" : "disabled");
    return allowed;
}

/* Last-resort bounded failure path: reboot instead of sleeping with BLE or a write active.
 * The resulting reset is not POWERON/EXT (no BLE window); an unconfirmed OTA image rolls back. */
static void ota_fatal_restart(const char *why)
{
    ESP_LOGE(TAG, "OTA shutdown failure: %s; restarting (no deep sleep)", why);
    esp_restart();
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

static void ota_cleanup_controller(void)
{
    const esp_bt_controller_status_t status = esp_bt_controller_get_status();
    if (status == ESP_BT_CONTROLLER_STATUS_ENABLED) {
        const esp_err_t err = esp_bt_controller_disable();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_bt_controller_disable failed: %s", esp_err_to_name(err));
        }
    }
    if (status != ESP_BT_CONTROLLER_STATUS_IDLE) {
        const esp_err_t err = esp_bt_controller_deinit();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_bt_controller_deinit failed: %s", esp_err_to_name(err));
        }
    }
}

/* Runs nimble_port_stop()/nimble_port_deinit() in a helper task so the main task can
 * enforce a bound. (nimble_port_stop() itself waits forever on internal semaphores.) */
static void ota_ble_stop_task(void *arg)
{
    ota_stop_ctx_t *ctx = (ota_stop_ctx_t *)arg;
    ctx->stop_rc = nimble_port_stop();
    if (ctx->stop_rc == 0) {
        /* Host task runs nimble_port_freertos_deinit() after nimble_port_run() returns. */
        vTaskDelay(pdMS_TO_TICKS(100));
        ctx->deinit_rc = nimble_port_deinit();
    } else {
        ctx->deinit_rc = ESP_FAIL;
    }
    ctx->done = true;
    vTaskDelete(NULL);
}

static void ota_teardown_ble_bounded(void)
{
    if (!s_host_started) {
        ota_cleanup_controller();
        return;
    }

    s_stop_ctx.done = false;
    s_stop_ctx.stop_rc = -1;
    s_stop_ctx.deinit_rc = ESP_FAIL;
    if (xTaskCreate(ota_ble_stop_task, "ota_ble_stop", OTA_STOP_TASK_STACK,
                    &s_stop_ctx, OTA_STOP_TASK_PRIO, NULL) != pdPASS) {
        ota_fatal_restart("BLE stop task creation failed");
    }

    const uint32_t deadline = ota_now_ms() + OTA_BLE_TEARDOWN_TIMEOUT_MS;
    while (!s_stop_ctx.done) {
        if ((int32_t)(ota_now_ms() - deadline) >= 0) {
            /* Never deinit the host underneath a still-running host task, and never sleep. */
            ota_fatal_restart("NimBLE stop/deinit timed out");
        }
        vTaskDelay(pdMS_TO_TICKS(50));
        esp_task_wdt_reset();
    }
    if (s_stop_ctx.stop_rc != 0 || s_stop_ctx.deinit_rc != ESP_OK) {
        ota_fatal_restart("NimBLE stop/deinit failed");
    }
    s_host_started = false;

    /* IDF 5.5 nimble_port_deinit() already disables/deinits the controller; this only
     * touches it if it is still active (partial teardown). */
    ota_cleanup_controller();
}

static void ota_wait_writer_exit(void)
{
    const uint32_t deadline = ota_now_ms() + OTA_WRITER_STOP_TIMEOUT_MS;
    while (!s_writer_exited) {
        if ((int32_t)(ota_now_ms() - deadline) >= 0) {
            /* Writer is stuck (e.g. blocked in esp_ota_write): reset, never sleep. */
            ota_fatal_restart("OTA writer did not stop");
        }
        vTaskDelay(pdMS_TO_TICKS(50));
        esp_task_wdt_reset();
    }
}

void ota_shutdown_bounded(void)
{
    if (!s_window_open && !s_host_started && s_writer_task == NULL) {
        return;
    }

    s_stopping = true;
    s_window_open = false; /* callbacks are ignored from here on */

    if (s_writer_task != NULL) {
        ota_wait_writer_exit();
        s_writer_task = NULL;
    }
    ota_teardown_ble_bounded();

    if (s_ringbuf != NULL) {
        vRingbufferDelete(s_ringbuf);
        s_ringbuf = NULL;
    }
    if (notify_sem != NULL) {
        vSemaphoreDelete(notify_sem);
        notify_sem = NULL;
    }
    ESP_LOGI(TAG, "BLE OTA window closed");
}

void ota_window_start(const tracker_config_t *cfg)
{
    if (s_start_attempted) {
        return;
    }
    s_start_attempted = true;
    s_window_open = false;

    if (!ota_cold_boot_allowed()) {
        return;
    }

    if (!cfg || !config_ota_passkey_valid(cfg->ota_passkey)) {
        ESP_LOGE(TAG, "BLE OTA disabled: TRACKER_OTA_PASSKEY must be a 6-digit PIN (100000-999999)");
        return;
    }

    s_window_s = (cfg && cfg->ota_window_s) ? cfg->ota_window_s : OTA_DEFAULT_WINDOW_S;
    s_progress_timeout_s = (cfg && cfg->ota_progress_timeout_s)
                               ? cfg->ota_progress_timeout_s
                               : OTA_DEFAULT_PROGRESS_TIMEOUT_S;

    esp_err_t err = esp_ble_ota_set_passkey(cfg->ota_passkey);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BLE OTA disabled: passkey configuration failed: %s", esp_err_to_name(err));
        return;
    }

    s_stopping = false;
    s_writer_exited = false;
    s_session_active = false;
    s_session_error = false;
    s_drop_session = false;
    s_drop_fw_len = 0;
    s_last_activity_ms = ota_now_ms();

    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();

    s_ringbuf = xRingbufferCreate(OTA_RINGBUF_SIZE, RINGBUF_TYPE_BYTEBUF);
    if (s_ringbuf == NULL) {
        ESP_LOGE(TAG, "ring buffer allocation failed");
        goto fail;
    }

    /* Counting semaphore with one token so the component's stop command
     * (xSemaphoreTake(notify_sem, portMAX_DELAY)) never blocks forever. */
    notify_sem = xSemaphoreCreateCounting(1, 1);
    if (notify_sem == NULL) {
        ESP_LOGE(TAG, "notify semaphore allocation failed");
        goto fail;
    }

    /* esp_ble_ota_host_init() calls esp_nimble_init() (VHCI transport setup only);
     * the BT controller must be initialized and enabled here, as in the Espressif example. */
    err = esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "classic BT release: %s", esp_err_to_name(err));
    }

    err = esp_bt_controller_init(&bt_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bt_controller_init failed: %s", esp_err_to_name(err));
        goto fail;
    }
    err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_bt_controller_enable failed: %s", esp_err_to_name(err));
        goto fail;
    }

    err = esp_ble_ota_host_init();
    if (err != ESP_OK) {
        /* Host task was not started; do not call nimble_port_stop(). */
        ESP_LOGE(TAG, "esp_ble_ota_host_init failed: %s", esp_err_to_name(err));
        goto fail;
    }
    s_host_started = true;
    s_window_open = true;

    err = esp_ble_ota_recv_fw_data_callback(ota_recv_cb);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ble_ota_recv_fw_data_callback failed: %s", esp_err_to_name(err));
        goto fail_bounded;
    }

    if (xTaskCreate(ota_writer_task, "ota_writer", OTA_WRITER_STACK, NULL,
                    OTA_WRITER_PRIO, &s_writer_task) != pdPASS) {
        ESP_LOGE(TAG, "writer task creation failed");
        s_writer_task = NULL;
        goto fail_bounded;
    }

    s_start_ms = ota_now_ms();
    ESP_LOGI(TAG, "BLE OTA window open for %" PRIu32 " s (progress timeout %" PRIu32 " s)",
             s_window_s, s_progress_timeout_s);
    return;

fail_bounded:
    ota_shutdown_bounded();
    return;
fail:
    s_window_open = false;
    ota_cleanup_controller();
    if (s_ringbuf != NULL) {
        vRingbufferDelete(s_ringbuf);
        s_ringbuf = NULL;
    }
    if (notify_sem != NULL) {
        vSemaphoreDelete(notify_sem);
        notify_sem = NULL;
    }
    ESP_LOGE(TAG, "BLE OTA window disabled (init failure)");
}

/* Called from the NimBLE host task. Must never block for long. */
static void ota_recv_cb(uint8_t *buf, uint32_t length)
{
    if (!s_window_open || s_stopping || s_drop_session || s_ringbuf == NULL) {
        return;
    }

    s_last_activity_ms = ota_now_ms();
    if (esp_ble_ota_get_fw_length() > 0) {
        s_session_active = true;
    }

    if (buf == NULL || length == 0) {
        return;
    }

    if (xRingbufferSend(s_ringbuf, buf, length, pdMS_TO_TICKS(OTA_ENQUEUE_TIMEOUT_MS)) != pdTRUE) {
        ESP_LOGE(TAG, "ring buffer full (%" PRIu32 " bytes rejected); aborting session", length);
        s_session_error = true;
    }
}

static void writer_reset_session(ota_writer_state_t *st, uint32_t fw_len, bool abort_handle)
{
    if (st->handle_active) {
        if (abort_handle) {
            const esp_err_t err = esp_ota_abort(st->handle);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_abort failed: %s", esp_err_to_name(err));
            }
        }
        st->handle_active = false;
    }
    st->handle = 0;
    st->part = NULL;
    st->recv_len = 0;
    st->fw_len = 0;

    s_session_active = false;
    s_session_error = false;
    s_drop_session = true;
    s_drop_fw_len = fw_len;
}

static void ota_writer_drain_ring(void)
{
    size_t sz = 0;
    void *item;
    while ((item = xRingbufferReceive(s_ringbuf, &sz, 0)) != NULL) {
        vRingbufferReturnItem(s_ringbuf, item);
    }
}

static void ota_writer_task(void *arg)
{
    (void)arg;
    if (esp_task_wdt_add(NULL) != ESP_OK) {
        ESP_LOGW(TAG, "OTA writer task watchdog subscription failed");
    }
    ota_writer_state_t st;
    memset(&st, 0, sizeof(st));

    while (!s_stopping) {
        esp_task_wdt_reset();
        const uint32_t now = ota_now_ms();
        uint32_t fw_len = esp_ble_ota_get_fw_length();

        if (s_drop_session) {
            /* Fresh session begins when the component clears fw length (stop cmd)
             * or announces a different length (new start cmd). */
            if (fw_len == 0 || fw_len != s_drop_fw_len) {
                s_drop_session = false;
                ota_writer_drain_ring();
            }
        } else if (s_session_error) {
            ESP_LOGE(TAG, "OTA receive failed; aborting session");
            esp_task_wdt_reset();
            writer_reset_session(&st, fw_len, true);
        } else {
            if (!s_session_active && !st.handle_active && fw_len > 0) {
                s_session_active = true;
                s_last_activity_ms = now;
            }
            const uint32_t timeout_ms = s_progress_timeout_s * 1000u;
            if ((s_session_active || st.handle_active) &&
                (uint32_t)(now - s_last_activity_ms) > timeout_ms) {
                ESP_LOGW(TAG, "OTA progress timeout (%" PRIu32 " s); aborting session",
                         s_progress_timeout_s);
                esp_task_wdt_reset();
                writer_reset_session(&st, fw_len, true);
            }
        }

        size_t item_size = 0;
        uint8_t *data = (uint8_t *)xRingbufferReceive(s_ringbuf, &item_size,
                                                      pdMS_TO_TICKS(OTA_RX_WAIT_MS));
        if (data == NULL) {
            continue;
        }
        if (s_stopping) {
            vRingbufferReturnItem(s_ringbuf, data);
            break;
        }
        if (s_drop_session || s_session_error) {
            vRingbufferReturnItem(s_ringbuf, data);
            continue;
        }
        if (item_size == 0) {
            vRingbufferReturnItem(s_ringbuf, data);
            continue;
        }

        if (!st.handle_active) {
            fw_len = esp_ble_ota_get_fw_length();
            st.part = esp_ota_get_next_update_partition(NULL);
            if (st.part == NULL) {
                ESP_LOGE(TAG, "no OTA update partition found");
                writer_reset_session(&st, fw_len, false);
                vRingbufferReturnItem(s_ringbuf, data);
                continue;
            }
            esp_task_wdt_reset();
            const esp_err_t err = esp_ota_begin(st.part, OTA_SIZE_UNKNOWN, &st.handle);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
                writer_reset_session(&st, fw_len, false);
                vRingbufferReturnItem(s_ringbuf, data);
                continue;
            }
            st.handle_active = true;
            st.recv_len = 0;
            st.fw_len = fw_len;
            ESP_LOGI(TAG, "OTA session started: partition=%s fw_len=%" PRIu32,
                     st.part->label, fw_len);
        }

        if (s_session_error) {
            ESP_LOGE(TAG, "OTA receive failed during write; aborting session");
            writer_reset_session(&st, fw_len, true);
            vRingbufferReturnItem(s_ringbuf, data);
            continue;
        }

        esp_task_wdt_reset();
        const esp_err_t werr = esp_ota_write(st.handle, data, item_size);
        if (werr != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed: %s (after %" PRIu32 " bytes)",
                     esp_err_to_name(werr), st.recv_len);
            writer_reset_session(&st, fw_len, true);
            vRingbufferReturnItem(s_ringbuf, data);
            continue;
        }
        st.recv_len += item_size;
        s_last_activity_ms = ota_now_ms();
        vRingbufferReturnItem(s_ringbuf, data);

        fw_len = esp_ble_ota_get_fw_length();
        if (fw_len > 0 && st.recv_len >= fw_len) {
            ESP_LOGI(TAG, "OTA image received (%" PRIu32 " bytes); finalizing", st.recv_len);
            esp_task_wdt_reset();
            esp_err_t err = esp_ota_end(st.handle);
            st.handle_active = false;
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
                writer_reset_session(&st, fw_len, false);
                continue;
            }
            err = esp_ota_set_boot_partition(st.part);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
                writer_reset_session(&st, fw_len, false);
                continue;
            }
            ESP_LOGI(TAG, "OTA complete; restarting into %s", st.part->label);
            s_session_active = false;
            esp_restart();
        }
    }

    /* Abort any partially written image before exiting. */
    writer_reset_session(&st, 0, true);
    ESP_LOGI(TAG, "OTA writer stopped");
    s_writer_exited = true;
    esp_task_wdt_delete(NULL);
    vTaskDelete(NULL);
}

bool ota_window_is_open(void)
{
    return s_window_open;
}

void ota_window_process(void)
{
    if (!s_window_open) {
        return;
    }

    const uint32_t window_ms = s_window_s * 1000u;
    const uint32_t extension_ms = OTA_CONNECTED_EXTENSION_S * 1000u;
    bool extension_logged = false;
    for (;;) {
        const uint32_t elapsed_ms = (uint32_t)(ota_now_ms() - s_start_ms);
        const bool connected = esp_ble_ota_is_connected();
        if (!ota_window_should_continue(elapsed_ms, window_ms, extension_ms, connected)) {
            if (connected && elapsed_ms >= window_ms + extension_ms) {
                ESP_LOGW(TAG, "BLE OTA connected extension limit (%" PRIu32 " s) reached; stopping BLE",
                         (uint32_t)OTA_CONNECTED_EXTENSION_S);
            } else {
                ESP_LOGI(TAG, "BLE OTA window expired; stopping BLE");
            }
            break;
        }
        if (connected && elapsed_ms >= window_ms && !extension_logged) {
            ESP_LOGI(TAG, "BLE OTA window extended while connected (max +%" PRIu32 " s)",
                     (uint32_t)OTA_CONNECTED_EXTENSION_S);
            extension_logged = true;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_task_wdt_reset();
    }

    ota_shutdown_bounded();
}

void ota_confirm_if_pending(void)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (run == NULL) {
        ESP_LOGW(TAG, "running partition unavailable for OTA confirm");
        return;
    }
    if (esp_ota_get_state_partition(run, &st) == ESP_OK &&
        st == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGI(TAG, "confirming pending OTA image in %s", run->label);
        const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_mark_app_valid_cancel_rollback failed: %s",
                     esp_err_to_name(err));
        }
    }
}
