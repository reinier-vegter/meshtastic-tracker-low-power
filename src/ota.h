#pragma once

#include <stdbool.h>
#include "config.h"

/* True only for ESP_RST_POWERON and ESP_RST_EXT. */
bool ota_cold_boot_allowed(void);

/* Starts the BLE OTA window (NimBLE + espressif/ble_ota); no-op unless cold boot. */
void ota_window_start(const tracker_config_t *cfg);

bool ota_window_is_open(void);

/* Runs the base window, extending it up to 600 s while a BLE connection is active
 * (or until OTA restart), enforcing the progress timeout and bounded BLE/writer
 * teardown before returning. On teardown failure it restarts the chip instead of
 * sleeping; it never returns with BLE or a writer still active. */
void ota_window_process(void);

/* Bounded immediate abort/teardown of any open window or active OTA session. Safe to
 * call when no window is open. On failure to stop the writer or NimBLE host it restarts
 * the chip rather than allowing deep sleep with BLE/writing active. */
void ota_shutdown_bounded(void);

/* Marks a pending-verify OTA image valid after a complete normal cycle. */
void ota_confirm_if_pending(void);
