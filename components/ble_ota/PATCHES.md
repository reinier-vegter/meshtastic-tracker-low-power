# ble_ota local patches

Upstream: `espressif/ble_ota` 0.1.18, Espressif esp-iot-solution commit
`e1a8f5c3e07d17218fbefeec996520536e2d282d`, `components/bluetooth/ble_profiles/esp/ble_ota`
(Apache-2.0, see `license.txt`).

Changes in `src/nimble_ota.c` and `include/ble_ota.h` (NimBLE, non-protocomm path only):

- `esp_ble_ota_set_passkey(passkey)` stores a mandatory 6-digit (100000-999999)
  static passkey before host init; `esp_ble_ota_host_init()` fails without one.
- SMP setup uses `BLE_SM_IO_CAP_DISP_ONLY`, MITM + LE Secure Connections,
  `sm_bonding=0`, and no key distribution; it calls
  `ble_sm_configure_static_passkey()` after `esp_nimble_init()` and before
  `nimble_port_freertos_init()`. A post-init static-passkey failure calls
  `nimble_port_deinit()` before returning `ESP_FAIL`. `CONFIG_BT_NIMBLE_STATIC_PASSKEY=y`
  is required (compiled with `#error` if missing).
- On connect, `ble_gap_security_initiate()` starts pairing; `BLE_HS_EALREADY` is
  treated as an already-running attempt.
- `esp_ble_ota_is_connected()` reports whether any GAP connection is active
  (connection count updated in CONNECT/DISCONNECT events, reset at host init), so
  the application can keep the OTA window open while a phone is connected.
- OTA characteristic flags add `_AUTHEN` permissions (and
  `NOTIFY_INDICATE_AUTHEN` for CCCDs), keeping the upstream base properties.
  Unauthenticated access is rejected; failed pairing never starts an OTA session.

Protocol, UUIDs, commands, framing, protocomm path, and pre-encrypted OTA path are
otherwise unchanged. Keep `CONFIG_OTA_WITHOUT_SECURITY=y` in this project: it selects
the non-protocomm Espressif profile and does not disable BLE link pairing.
