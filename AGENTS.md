# Agent notes

- Build uses PlatformIO Core 6.2.1 from `$HOME/.venvs/pioarduino/bin/pio` (Python 3.14). The `pio` on PATH (`~/.local/bin/pio`) is Core 6.2.0 on Python 3.15 and is rejected by the pioarduino ESP-IDF builder. VS Code tasks prepend the venv to PATH.
- Build: `$HOME/.venvs/pioarduino/bin/pio run -e heltec_v4` (ESP-IDF 5.5.5, pioarduino platform 55.03.312).
- Host tests: `bash test/host/test.sh` (8 assert-based suites: battery_math, fem_power, schedule, config, mesh_format, gnss_parse, mesh_frame with OpenSSL EVP, mesh_payload; built into `build/host/`). `mesh_frame` links `-lcrypto`; config tests use `test/host/stubs/` (`esp_err.h`, `esp_log.h`) and `-Iconfig`.
- Configuration is compiled in from `config/tracker_local.h` (gitignored; copied from repo template `config/tracker_local.example.h`): all tunables, channel name and PSK (hex or Meshtastic base64), LoRa settings, node identity, sleep/OTA/GNSS settings. There is no Kconfig/menuconfig and no tracker config in NVS. Add new settings to `tracker_config_t`/`config_load()` and `config/tracker_local.h` (and the example template).
- Managed components: only `espressif/ble_ota` 0.1.18 in `src/idf_component.yml`. Vendored components live in `components/`: nanopb 0.4.9.3, Meshtastic 2.7.26 generated protos (GPL-3.0), minmea (WTFPL), RadioLib 8.0.0 (MIT) with local bounded-BUSY-timeout patches in `RadioLib/PATCHES.md`.
- `components/minmea/minmea.c` is patched to use `minmea_timegm()` because ESP-IDF newlib has no `timegm()`.
- `espressif/ble_ota` NimBLE mode references a global `SemaphoreHandle_t notify_sem` (non-static) that the application must define.
- NVS is initialized in `main.c` for ESP-IDF/BLE internals only and is never erased (`nvs_flash_erase()` is forbidden). Tracker config never goes in NVS; on NVS init errors log and continue.
- Task watchdog: `main.c` sets 120 s, `trigger_panic = true`, subscribes `app_main` and the OTA writer task, and feeds at progress points (GNSS loop, OTA window/writer, between TX). A timeout resets the chip (not POWERON/EXT, so no BLE window).
- OTA shutdown must stay bounded: writer exit wait 5 s, NimBLE stop/deinit in a helper task 10 s; on timeout/failure `ota_fatal_restart()` reboots instead of sleeping or deiniting a live host. Never start the OTA window during a low-battery confirmation/permanent path.
- `tx_power_dbm` is the requested output at the FEM port; `fem_power_convert()` subtracts the 2.7.26 Heltec GC1109/KCT8103L gain table and clamps the SX1262 setting to −9 dBm.
- RTC state version is 2 (includes `gnss_powered_off` so recovery after VGNSS power-off uses the 90 s cold timeout).
- Requirements: `REQUIREMENTS.md`; design: `DESIGN.md`.
