# Low-power Meshtastic GPS tracker firmware — Implementation design

Status: approved for implementation (2026-12-27); board catalog extension 2026-12-29 (FR-11); requirements in `REQUIREMENTS.md` (updated with the FR-7/FR-8 corrections, board catalog and decisions below).
Target: Heltec WiFi LoRa 32 V4 (ESP32-S3, SX1262 + FEM, 16 MB flash, L76K GNSS) by default, plus generated Meshtastic ESP GPS board descriptors under `boards/meshtastic/`; battery/power flavour selected in config (`none`, `liion_usb`, `liion_solar`, `lead_acid_12v`, `agm_gel_12v`): default Meshtastic Heltec V4 lithium setup on GPIO1/ADC1_CH0; 12 V flooded/AGM-gel divider profiles on GPIO6/ADC1_CH5.

## 1. Approach and recorded decisions

Standalone ESP-IDF application built with PlatformIO, reusing existing libraries/components for everything protocol-heavy. Custom code is limited to wiring and the small Meshtastic packet layer (~800–900 lines of C).

Decisions (user-approved):
- **Protobuf**: vendor nanopb 0.4.9.x + the Meshtastic 2.7.26 generated nanopb files. GPL-3.0 obligations apply if the firmware is ever distributed; private use carries none.
- **Configuration (updated 2026-12-27 at user request, battery profiles 2026-12-29)**: all settings are compiled into the firmware from `config/tracker_local.h` (gitignored, copied from repo template `config/tracker_local.example.h`): tunables (sleep intervals, battery flavour/toggles/overrides, OTA window, GNSS, LoRa/channel settings, node identity) plus channel name and PSK. There is no menuconfig step and no tracker config in NVS. Reconfigure by editing the file, rebuilding and flashing/OTA. The NVS partition stays reserved for ESP-IDF/BLE internals and is never erased by the firmware.
- **OTA**: Espressif `espressif/ble_ota` 0.1.18 NimBLE profile (vendored in `components/ble_ota` with authenticated-pairing patches) for the official ESP BLE OTA Android/iOS app; BLE pairing requires a compiled-in 6-digit static passkey; no Meshtastic phone API, no custom phone app.
- **BLE gate**: 300 s window only when `esp_reset_reason()` is `ESP_RST_POWERON` or `ESP_RST_EXT`.
- **Battery profiles (2026-12-29)**: one config string `TRACKER_BATTERY_TYPE` selects `"none"`, `"liion_usb"`, `"liion_solar"`, `"lead_acid_12v"` or `"agm_gel_12v"`; profiles bundle pins/ADC/OCV/charging/absent/low-battery policy. Optional simple toggles `TRACKER_BATTERY_LOW_BATT_PCT` and `TRACKER_BATTERY_HARD_OFF`; advanced overrides apply after profile defaults and before threshold derivation. No LiFePO4 preset in this change (same mechanism can add it later).
- **Charging latch**: voltage hysteresis in RTC memory; enabled by default only for 12 V flooded/AGM-gel (enter > 13.0 V, exit < 12.8 V). 1S Li-ion profiles disable charging detection by default (Li-ion charger CV equals full-cell OCV; Heltec V4 exposes no VBUS/charger status pin); advanced thresholds can enable it (`0/0` disables).
- **Fast-mode hold (2026-12-30)**: fast interval 300 s while charging or moved and for 1800 s after the last charging/movement sample; persisted in RTC (`fast_hold_until_s`, state version 3), so failed fixes and single sub-threshold cycles do not drop straight back to 900 s.
- **Low battery**: default recoverable deep sleep at profile cutoff (Li-ion 0 % = 3100 mV; flooded 10 % = 11960 mV; AGM/gel 10 % = 11880 mV) with recovery +5 % for Li-ion and +10 % for 12 V (3200 / 12020 / 11960 mV). Confirmed low enters hourly battery-only recheck sleep; `TRACKER_BATTERY_HARD_OFF 1` selects permanent no-wakeup sleep. Battery-absent floor skips telemetry/protection and runs normal timer cycles (no stay-awake hack); PC USB host debug still holds the console awake and overrides low-battery state.
- **FEM**: auto-detect GC1109 vs KCT8103L via GPIO2, adapting Meshtastic's `LoRaFEMInterface` sequences; no user board-revision setting needed (`TRACKER_FEM` in `config/tracker_local.h` can force it).
- **Board catalog (2026-12-29)**: borrow Meshtastic v2.7.26 ESP GPS board descriptions as a checked-in generated catalog (`boards/meshtastic/`), never fetched at build time. One extraction/generation tool `tools/meshtastic_sync/sync_boards.py` (with `--check`) reads a local upstream checkout plus its resolved `pio project config --json-output`; reviewed exceptions live only in `boards/meshtastic/overrides.json`. Only ESP GPS envs are imported; display-only aliases canonicalize into one board only when hardware fields match; unresolved symbols/pins fail closed into catalog-only blockers (PMU AXP192/AXP2101, BQ27220 gauge, expanders, `variant.cpp` hooks). Heltec V4 remains board index 0 with its existing behavior (VEXT unmanaged). Support tiers: `catalog-only`, `unverified`, `compile-tested`, `bench-tested`, `low-power-verified`, `ota-verified` in the manifest; only actually built envs are `compile-tested`, no generated board is hardware-verified. The periodic agent brief is embedded at `tools/meshtastic_sync/AGENT_BRIEF.md`.
- **Tests/UX**: shallow host tests via bash script; `.vscode/tasks.json` task set; semver via `version.txt`.

## 2. Environment and toolchain (verified locally)

- PlatformIO Core 6.2.1 in `$HOME/.venvs/pioarduino/bin/pio` (Python 3.14) is the working build CLI; `~/.local/bin/pio` is an older Core 6.2.0 on Python 3.15 rejected by the pioarduino builder. Installed platforms: official `espressif32` 6.13.0 and pioarduino `espressif32` 55.03.312. VS Code tasks prepend `~/.venvs/pioarduino/bin` to PATH.
- Pin `platform = https://github.com/pioarduino/platform-espressif32/releases/download/55.03.312-1/platform-espressif32.zip`; it uses the already-installed `framework-espidf` 3.50505.0 (ESP-IDF 5.5.5) and `toolchain-xtensa-esp-elf` 14.2.0. Fallback: `platform = espressif32` (6.13.0, installs IDF 5.5.3).
- pioarduino's ESP-IDF builder installs `idf-component-manager ~= 2.4.11`, so `idf_component.yml` managed components work (verified by builds of `espressif/ble_ota`).
- VS Code (codium, `/usr/bin/codium`) has PlatformIO IDE 3.3.7 and pioarduino IDE 1.4.10 extensions; no ESP-IDF extension, no `idf.py` on PATH.
- No Heltec V4 board in PlatformIO → custom `boards/heltec_v4.json`. PlatformIO ESP-IDF layout: root `CMakeLists.txt`, main component in `src/` with `src/CMakeLists.txt` and `src/idf_component.yml`, local components in `components/`, managed downloads in `managed_components/` (gitignore).

## 3. Reuse inventory and custom gaps

| Need | Reused | Custom gap |
|---|---|---|
| Build/flash/monitor | PlatformIO `framework = espidf`, pioarduino platform, VS Code PlatformIO extension, `size` target | `platformio.ini`, board JSON, `partitions.csv`, `sdkconfig.defaults`, `.vscode/tasks.json`, `version.txt` |
| LoRa SX1262 TX | **RadioLib 8.0.0** (MIT), vendored in `components/RadioLib/` with bounded SX126x BUSY waits (`PATCHES.md`), native `EspHal`; same library Meshtastic 2.7.26 uses (`SX126xInterface.cpp`) | `radio.cpp` (~100 lines): `EspHal(sck=9, miso=11, mosi=10, SPI2_HOST)`, `Module(NSS=8, DIO1=14, RST=12, BUSY=13)`, `SX1262`, FEM detect/control, TX/sleep, C wrapper; `fem_power.c` ports the 2.7.26 GC1109/KCT8103L TX gain tables |
| GNSS | **minmea** (vendored, WTFPL) for GGA/RMC; ESP-IDF UART driver; L76K power pins | `gnss.c` (~150 lines): UART1 9600 TX38/RX39, reset/standby/power sequencing, both power strategies, fix struct, timeouts; `gnss_parse.c` pure NMEA state/fix acceptance (host-tested) |
| Protobuf payloads | **nanopb 0.4.9.x** + Meshtastic 2.7.26 generated files (mesh, channel, config, device_ui, module_config, portnums, telemetry, xmodem — transitive set) | Fill structs + `pb_encode` (~40 lines) |
| Channel encryption | **mbedTLS** `mbedtls_aes_crypt_ctr` (ESP-IDF); Meshtastic `CTRCommon::setCounterSize(4)` is a big-endian 32-bit counter in bytes 12–15, matching mbedTLS AES-CTR for < 2^32 blocks | ~60 lines: PSK expansion, channel hash, nonce, AES-CTR |
| Packet framing | no reusable library | `mesh_format.c` (~90 lines pure C): 16-byte header, packet-ID seed/increment, channel hash, PSK expansion, nonce; host-testable |
| Battery / charger | ESP-IDF `esp_adc` oneshot + curve-fitting calibration; Meshtastic Heltec V4 Li-ion and 12 V divider hardware; Heltec V4 solar input charges JST 1S Li-ion in hardware | `battery.c` + `battery_math.c` + `battery_profile.c`: profiles for none/USB Li-ion/solar Li-ion/12 V flooded/12 V AGM-gel, 15-sample average × multiplier, OCV table and threshold helper, charging latch, absent floor, recoverable low-battery state |
| Wake/sleep | ESP-IDF deep sleep, `RTC_DATA_ATTR`, timer wakeup, `gpio_hold_en`/`gpio_deep_sleep_hold_en` | `schedule.c` (~100 lines pure C): interval, fast-mode hold, movement distance, low-battery state machine; `main.c` orchestration |
| BLE OTA | **Vendored `espressif/ble_ota` 0.1.18** (`components/ble_ota`, Apache-2.0, local pairing patch) + `esp_ota` + bootloader rollback | `ota.c` (~150 lines): cold-boot gate, passkey validation, bounded writer task adapted from Espressif example, timeouts, teardown, confirm |
| Config | Single gitignored header compiled in (`config/tracker_local.h`, template `config/tracker_local.example.h`); NVS stays for IDF/BLE internals | `config.c` (~150 lines): fill struct from compiled macros, validate ranges, parse PSK hex, no secrets in logs |
| Board descriptors | Meshtastic v2.7.26 ESP GPS `variants/` and `platformio.ini` (GPL-3.0) as checked-in generated data | `tools/meshtastic_sync/sync_boards.py` (preprocessor/probe extraction, canonicalization, generation, `--check`); `boards/meshtastic/{manifest.json,overrides.json,boards_generated.h,envs.ini,partitions_*mb.csv,sdkconfig.*.defaults}`; `boards/mst_*.json`; `src/board.c/.h`, `src/board_power.c/.h` |

`src/idf_component.yml` declares only the IDF version. `espressif/ble_ota` 0.1.18 is vendored as `components/ble_ota/` (upstream commit `e1a8f5c3e07d17218fbefeec996520536e2d282d`, Apache-2.0; local patch in `components/ble_ota/PATCHES.md`) because its GATT table and SMP setup had to require authenticated pairing. Its manifest still pulls `esp_encrypted_img` 2.7.2, `esp_secure_cert_mgr` 2.9.4 and `cmake_utilities` 0.5.3 transitively. NimBLE config: `CONFIG_BT_ENABLED=y`, `CONFIG_BT_NIMBLE_ENABLED=y`, `CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=8192`, `CONFIG_BT_NIMBLE_STATIC_PASSKEY=y`, `CONFIG_OTA_WITHOUT_SECURITY=y` (profile selection, not link security). `CONFIG_FREERTOS_HZ=1000` is required by RadioLib's ESP-IDF HAL. The ble_ota component in NimBLE mode references a non-static global `SemaphoreHandle_t notify_sem` that `ota.c` must define and create.

Vendored components (resolved):
- `components/nanopb/` — nanopb 0.4.9.3 sources `pb.h`, `pb_common.c/.h`, `pb_encode.c/.h`, `pb_decode.c/.h` (zlib).
- `components/meshtastic_proto/` — generated `.pb.h/.pb.cpp` from `meshtastic/firmware` tag `v2.7.26.54e0d8d`, `src/mesh/generated/meshtastic/`: mesh, channel, config, device_ui, module_config, atak, portnums, telemetry, xmodem (GPL-3.0; license retained). `mesh.pb.h` pulls the transitive set and `module_config.pb.h` pulls `atak.pb.h`.
- `components/minmea/` — minmea.c/h at kosma/minmea commit `c43c9e7c5ed788122a9d8a5445679e1594f8a030` (WTFPL), with `minmea_timegm.c` and a one-line call patch because ESP-IDF newlib lacks `timegm()`.
- `components/ble_ota/` — `espressif/ble_ota` 0.1.18 (Apache-2.0, `license.txt`), with local patches for static-passkey authenticated pairing, no bonding, and `_AUTHEN` GATT permissions (`PATCHES.md`).
- `components/RadioLib/` — RadioLib 8.0.0 (MIT, upstream commit `72be77dafe64ed10d8ade01b59744f684accf21c`, `src/` + `CMakeLists.txt` + `license.txt`), locally patched to bound the two unbounded SX126x BUSY-pin waits to 1000 ms (`RADIOLIB_ERR_SPI_CMD_TIMEOUT`); see `RadioLib/PATCHES.md`.

## 4. Project layout

```
CMakeLists.txt              # ESP-IDF project (include IDF project.cmake)
platformio.ini              # env:heltec_v4 (pioarduino platform URL, espidf, board, monitor) + extra_configs boards/meshtastic/envs.ini
version.txt                 # semver, e.g. 0.1.0
partitions.csv              # nvs 0x9000/0x5000, otadata 0xe000/0x2000, ota_0 0x10000/0x640000, ota_1 0x650000/0x640000
sdkconfig.defaults          # FREERTOS_HZ=1000, 16MB flash, custom partitions, NimBLE static passkey, OTA w/o security, rollback
boards/heltec_v4.json       # ESP32-S3, 16 MB flash, derived from esp32-s3-devkitc-1
boards/meshtastic/          # generated catalog: manifest.json, overrides.json, boards_generated.h, envs.ini, partitions_{4,8,16}mb.csv, sdkconfig.<id>.defaults
boards/mst_<id>.json        # generated PlatformIO board JSONs with SDK defaults + TRACKER_BOARD_INDEX cmake args
tools/meshtastic_sync/sync_boards.py   # extraction/generator/--check
tools/meshtastic_sync/AGENT_BRIEF.md   # embedded periodic sync agent task
src/CMakeLists.txt
src/idf_component.yml       # IDF version only (ble_ota vendored in components/ble_ota)
config/tracker_local.example.h  # repo template (placeholders)
config/tracker_local.h          # gitignored local config: tunables + channel/PSK + identity
src/main.c
src/board.c/.h              # per-board descriptor lookup (compile-time TRACKER_BOARD_INDEX) + board_current()
src/board_power.c/.h        # VEXT / PIN_POWER_EN / LORA_EN rail sequencing and deep-sleep holds
src/config.c/.h
src/state.c/.h              # RTC_DATA_ATTR state (version 3)
src/battery.c/.h
src/battery_math.c/.h       # pure
src/battery_profile.c/.h    # battery flavour presets
src/schedule.c/.h           # pure
src/gnss.c/.h
src/gnss_parse.c/.h         # pure NMEA parser/fix acceptance
src/radio.cpp/.h            # RadioLib/C++ + C wrapper
src/fem_power.c/.h          # pure FEM TX power conversion
src/mesh_format.c/.h        # pure
src/mesh_payload.c/.h       # pure nanopb payload encoders
src/mesh_frame.c/.h         # pure frame builder + CTR callback
src/mesh_tx.c/.h
src/ota.c/.h
components/nanopb/  components/meshtastic_proto/  components/minmea/  components/ble_ota/  components/RadioLib/
test/host/test.sh  test/host/test_*.c  test/host/test_meshtastic_sync.py  test/host/stubs/  test/host/config*_fixture/  (14 suites)
.vscode/tasks.json
.gitignore                  # .pio, managed_components, sdkconfig.*, config/tracker_local.h
```

## 5. Modules, interfaces, data flow

### state.h — RTC-retained state (`RTC_DATA_ATTR`)
Magic + version (current 3), `charging_latched`, last transmitted position (`valid`, lat_e7, lon_e7), uptime accumulator in seconds (add planned sleep interval on sleep; wall clock resets on wake), `fast_hold_until_s` (fast-interval hold deadline in uptime seconds), NodeInfo last-sent uptime, `packet_id`, low-battery confirmation count / hibernation marker, `gnss_powered_off` (set when a cycle powers VGNSS down so the next fix uses the cold timeout and reset pulse; cleared after `gnss_init`).
Validation on any boot: bad magic/version → defaults (`charging=false`, no position, count=0, uptime=0, `fast_hold_until_s=0`, `gnss_powered_off=false`). On deep-sleep wake keep `packet_id`, charging latch, fast hold deadline and low-battery count/marker. On non-deep-sleep resets always reseed `packet_id = nonzero(esp_random())`, reset low-battery count and clear `charging_latched` and `fast_hold_until_s` (stale latch/hold across OTA/reset fixed). Hibernation uses the reserved `low_batt_count` value `UINT8_MAX` (confirm_count max 10), avoiding an RTC layout/version change.

### board.c/.h and board_power.c/.h — board descriptors
- `tracker_board_t` holds id/display_name, hw_model, flash_mb, soc, rails (VEXT pin/polarity/managed, PIN_POWER_EN, SX126X_POWER_EN, ANT_SW, LORA_EN), FEM (none/GC1109/KCT8103L/both pins and PA rail), up to 4 radio descriptors (RF95/SX1262/SX1268/LLCC68 pins, RXEN/TXEN, DIO2 RF switch, TCXO optional/voltage, max power, PA ramp), GNSS descriptor (RX/TX/baud, enable/reset/standby pins and polarities, optional flag), and battery descriptor (none or ADC unit/channel/GPIO, control pin/polarity/pull-up, attenuation, multiplier, reviewed custom OCV + absent floor).
- `board_current()` indexes the generated `g_boards[]` via compile-time `TRACKER_BOARD_INDEX` (default 0 = `heltec_v4`); generated board JSONs pass `-DTRACKER_BOARD_INDEX=<n>` via `build.cmake_extra_args` together with `-DSDKCONFIG_DEFAULTS=...`. `board_count()`/`board_at()`/`board_by_id()` support host tests and diagnostics.
- `board_power_init()` drives VEXT (if `vext_managed`), `PIN_POWER_EN` and `LORA_EN` on; `board_power_sleep()` drives them off and holds. Heltec V4 override sets `vext_managed=false` so GPIO36 stays untouched. `main.c` calls these on normal and sleep paths; radio/GNSS descriptor pin handling lives in `radio.cpp`/`gnss.c`.
- Generated files and provenance: `boards/meshtastic/manifest.json` records upstream repo/tag/commit/license, per-board status/blockers/verification tier and descriptor; `boards/meshtastic/overrides.json` is the only hand-edited input (display name, `vext_managed`, `block_reason`, `notes`, `verification`). `sdkconfig.<id>.defaults` pins target/flash/partition table/FREERTOS_HZ/NimBLE/rollback/console; 4/8/16 MB partition tables give two OTA slots.
- `tools/meshtastic_sync/sync_boards.py` preprocesses variant headers with the host compiler (`cc -E -dM`), probes pin/value macros, resolves radio/FEM/GNSS/battery/rails, canonicalizes aliases (display/tft-only envs merge only when hardware fields match), and fails closed: unresolved symbols or unsupported hardware become explicit blockers and `catalog-only` entries with no firmware descriptor. It never fetches or builds; `--check` verifies deterministic regeneration and staleness. `boards/meshtastic/overrides.json` is not overwritten.

### config.c/.h — configuration
- Struct holds all FR-10 tunables: compiled from `config/tracker_local.h` defaults + FR-7 (confirm_count 3, confirm_delay_s 60), battery profile outputs (`battery_enabled`, GPIO, ADC channel, control GPIO/active level, attenuation, multiplier, OCV point count/table, charging detect/enter/exit, absent floor, low-battery percent/hard-off/recheck interval, derived cutoff/recovery mV), OTA window 300 s / progress timeout 60 s / 6-digit passkey, GNSS timeouts 60/90 s, GNSS sleep strategies for fast and slow cycles (standby / power-down each), LoRa params (freq, bandwidth, SF, CR, sync word, preamble, TX power), hop limit (default 3), `lora_region` label (default `EU_868`, non-empty, explicit RF params drive the radio), intervals, `nodeinfo_heartbeat_s` (default 86400), movement threshold, node number, names, channel name + PSK.
- `config_load()` fills the struct from the compiled macros in `config/tracker_local.h` (no NVS read/write, no schema version). Battery order: map `TRACKER_BATTERY_TYPE` → load `battery_profile_load()` defaults → for non-explicit-wiring profiles replace wiring/calibration from the selected board descriptor and, if the board has a reviewed custom OCV, replace OCV + absent floor; explicit-wiring profiles (`lead_acid_12v`, `agm_gel_12v`) keep their GPIO6/ADC1_CH5 wiring → apply simple/advanced `#ifdef` overrides including `TRACKER_BATTERY_ADC_UNIT`, `TRACKER_BATTERY_CTRL_PULLUP` and OCV table → validate `LOW_BATT_PCT` 0–95 and OCV table → derive cutoff and recovery (`pct + 5`) via `battery_ocv_mv_for_pct()` → set `battery_charging_detect` from thresholds (`0/0` disabled; mixed zero/nonzero invalid in `config_is_valid()`). A board whose descriptor has no battery ADC rejects any enabled battery flavour with a specific board error; unknown flavour or invalid derived battery config invalidates ordinary config (no TX; cold-boot BLE OTA still possible with valid PIN; timer wake still sleeps). Missing/invalid channel/PSK/node identity → invalid config too.
- The OTA passkey is validated by `config_ota_passkey_valid()` (100000–999999), separately from `config_is_valid()`: an invalid PIN disables only BLE OTA and never disables ordinary tracking. Never log the PIN.
- PSK parsing accepts hex (2/32/64 digits) or Meshtastic base64 (padded; 1/16/32 bytes); never log PSK. Invalid PSK → invalid config. `config/tracker_local.h` is gitignored and never committed; `config/tracker_local.example.h` is the tracked placeholder template.

### battery.c / battery_math.c / battery_profile.c

- `battery_profile.c`: static presets and `battery_profile_load(name, out)`:
  - `"none"`: disabled; normal timer sleep; no measurement/telemetry/protection.
  - `"liion_usb"`: GPIO1/ADC1_CH0, ctrl37 active high, 2.5 dB, ×5.1205, OCV 4190..3100; charging 0/0 (disabled); absent 2600 mV; cutoff pct 0; confirm 3/60; recheck 3600 s; hard_off false.
  - `"liion_solar"`: same hardware/OCV/policy; absent 0 (disabled) so deep discharge hibernates and can recover; charging 0/0.
  - `"lead_acid_12v"`: GPIO6/ADC1_CH5, ctrl -1, 2.5 dB, ×16.44; flooded OCV 12650..11890; charging 13000/12800; absent 6000; cutoff pct 10, recovery +10.
  - `"agm_gel_12v"`: same 12 V hardware; generic AGM/gel OCV 12850, 12750, 12650, 12540, 12420, 12300, 12180, 12060, 11960, 11880, 11800; charging 13000/12800; absent 6000; cutoff pct 10, recovery +10.
  - All profiles confirm 3 × 60 s, hard_off false, recheck 3600 s (overridable). Derived thresholds: Li-ion 3100/3200 mV (+5 %), flooded 11960/12020 mV (+10 %), AGM/gel 11880/11960 mV (+10 %).
- `battery_math.c` pure: `battery_percent_ocv(mv, ocv, points)` (descending table, 100 % at first point, 0 % at last, full segment interpolation then one truncation per Meshtastic 2.7.26); `battery_ocv_mv_for_pct(pct, ocv, points, &mv)` (inverse piecewise-linear threshold helper for cutoff/recovery, rounded to nearest mV, rejects non-descending tables); `charging_latch_update(latched, mv, enter, exit)` hysteresis.
- `battery.c`: `esp_adc` oneshot using configured ADC unit/channel/attenuation, optional divider-enable/control GPIO (driven only while sampling, or configured with internal pull-up when the descriptor says `ctrl_pullup`), curve-fitting calibration, 15 samples averaged × multiplier → mV and percent. ADC failure returns error; no fabricated voltage/percent; skip telemetry. Board descriptors with `atten_db == 0`/missing calibration fall back to the documented line-fitting path on classic ESP32 (`CONFIG_IDF_TARGET_ESP32`), otherwise curve-fitting.

### gnss.c/.h
- Descriptor-driven UART1 8N1: baud + ESP TX/RX from `board_current()->gnss` (Heltec V4 default 9600, ESP TX 38 → GPS, ESP RX 39 ← GPS). Enable/reset/standby pins and polarities come from the descriptor; absent pins (`-1`) are skipped. Heltec V4: reset GPIO42 low >100 ms then high, VGNSS GPIO34 active low (on), standby GPIO40 high = wake/active / low = standby; PPS unused.
- Strategies (selected per cycle from the upcoming fast/slow interval): **standby** (default): keep VGNSS on; drive GPIO40 low and hold GPIO34/40 through sleep with `gpio_hold_en` + `gpio_deep_sleep_hold_en` (release holds on wake), next wake drive GPIO40 high for a hot start. **power-down**: VGNSS high before sleep and `gnss_powered_off` recorded in RTC, so the next wake cold-starts with the 90 s timeout and a reset pulse. On wake, parse NMEA until valid fix or timeout (60 s hot / 90 s cold). The config chooses fast-cycle (charging/moved/fast hold, 300 s) and slow-cycle (900 s) strategies independently.
- minmea parses GGA/RMC (accept GP/GN/GL/GB talkers): valid fix requires GGA quality > 0 and RMC status A; lat/lon in 1e-7°, altitude, satellites, HDOP/PDOP/VDOP, UTC date/time → epoch seconds, location source GNSS. Reject zero/ invalid coordinates.
- `gnss_fix_t {bool valid; int32_t lat_e7, lon_e7; int32_t alt_m; uint32_t epoch; uint8_t sats; uint16_t hdop_centi, pdop_centi, vdop_centi; ...}`.

### schedule.c/.h (pure)
- `moved = distance_m(lat1, lon1, lat2, lon2) > threshold_m` (default 100 m; equirectangular/haversine, double okay on host and target).
- Fast hold: `schedule_fast_hold_update(charging, moved, uptime_s, &fast_hold_until_s)` refreshes the deadline to `uptime_s + 1800` on charging/moved (returns false; current evidence already selects fast) and otherwise returns true while the deadline is in the future (`(int32_t)(deadline - uptime_s) > 0`, wrap-safe).
- Interval: 300 s if charging, moved, or fast hold active; else 900 s. No valid fix → moved = false, existing hold unchanged.
- Low-battery state machine:
  - `count` consecutive low samples in ordinary confirmation (`mv < cutoff_mv`, derived from profile percent): low sample increments `count`; `count <= confirm_count` → CONFIRM (skip GNSS/TX, sleep `confirm_delay_s` = 60 s); `count > confirm_count` (initial + 3 low re-checks) → confirmed low. Any sample `mv >= cutoff_mv` during confirmation resets `count = 0`, NONE (normal cycle). `confirm_count` validated <= 10.
  - Confirmed low: `HARD_OFF=1` → PERMANENT (no wakeup source); else mark hibernation with `low_batt_count = TRACKER_LOW_BATT_HIBERNATE` (`UINT8_MAX`) and sleep `recheck_s` (default 3600 s).
  - Hibernation (`schedule_low_batt_is_hibernating`, `schedule_low_batt_hibernate_step`): `mv >= recovery_mv` (cutoff + 5 % SoC) clears marker (`count=0`) and returns RECOVER (normal cycle uses cold GNSS timeout because `gnss_powered_off` was held true); any valid reading below recovery keeps marker/STAY (including readings between cutoff and recovery). Exact `== recovery_mv` recovers. Failed measurement during confirmation/hibernation keeps the state and never resumes GNSS/TX. Absent or PC USB debug clears the marker/count and overrides low-battery behavior.
  - State count/marker stored in RTC (no layout/version change). Battery disabled (`none`) skips this state machine.
- Movement reference: only update `last_pos` after a valid fix and successful radio TX; TX failure leaves reference unchanged.

### mesh_format.c/.h (pure)
- `mesh_build_header(...)`: 16 bytes LE: `to=0xFFFFFFFF`, `from=node_num`, `id=packet_id`, `flags = hop_limit | (want_ack<<3) | (via_mqtt<<4) | (hop_start<<5)` (want_ack=0, via_mqtt=0, hop_start=hop_limit), `channel=hash`, `next_hop=0`, `relay_node=node_num & 0xFF`.
- Packet IDs: nonzero random base from `esp_random()` at each non-deep-sleep boot; increment per packet; skip 0 on wrap (`0xFFFFFFFF → 1`). Never reuse across resets.
- `mesh_expand_psk`: follow 2.7.26 `Channels.cpp::getKey`: 1-byte alias → default key with last byte += alias−1; 16-byte key = AES-128; 32-byte key = AES-256; nonstandard lengths padded as upstream; verify against source and golden vectors.
- Channel hash = XOR(channel name bytes) XOR XOR(key bytes).
- Nonce: bytes 0–3 packet id LE, 4–7 zero, 8–11 from LE, 12–15 zero (4-byte big-endian counter block starting at 0).

### mesh_tx.c/.h
- nanopb encode: `Data{portnum, payload}` wrapping serialized `Position` / `Telemetry` / `NodeInfo`; portnums 3 / 67 / 4.
- Position: `latitude_i`, `longitude_i`, `altitude`, `location_source = GNSS/LOC_INTERNAL per 2.7.26`, `timestamp` and `time` = fix epoch seconds, `sats_in_view`, `HDOP`/`PDOP` (1/100 units), `precision_bits` if derivable; set nanopb `has_*` flags. Telemetry: `DeviceMetrics{battery_level, voltage, uptime_seconds}` (voltage in V, e.g. 12.34f; uptime from the RTC uptime accumulator), `Telemetry.time` = GPS epoch if available (else omit/has_time=false). NodeInfo: `num`, `user{id="!xxxxxxxx", long_name, short_name, hw_model=110}` (no public key).
- `mesh_frame.c` (pure, host-tested) builds the 16-byte header + AES-CTR ciphertext through a CTR callback; `mesh_tx.c` supplies mbedTLS AES-CTR and calls `radio_tx()`. Host golden test encrypts a 40-byte payload with OpenSSL EVP (covers second and third CTR blocks).
- NodeInfo sent on cold boot and every `cfg->nodeinfo_heartbeat_s` (default 86400 s) using RTC uptime accumulator.
- No extra telemetry after ADC failure; no invalid position; skip TX if config invalid.

### radio.cpp/.h
- Descriptor-driven RadioLib: for each candidate radio in `board_current()->radios`, `EspHal(sck, miso, mosi, SPI2_HOST)` and `Module(rst/busy/irq/cs)` from the descriptor, then probe RF95 (`SX1278`) or SX1262/SX1268/LLCC68 with the matching begin path. Init: `begin(freq, bw_khz, sf, cr, sync_word, tx_power, preamble_len, tcxo, useRegulatorLDO=false)`, `setDio2AsRfSwitch(descriptor.dio2_rf_switch)`, `explicitHeader()`, `setCRC(2)`, `setCurrentLimit(140)`, optional PA ramp and RXEN/TXEN pins. TCXO voltage comes from the descriptor (optional TCXO retries XTAL); max power clamps to descriptor (RF95 RFO path included). Heltec V4 descriptor reproduces the previous SX1262 pins/TCXO/FEM setup. Match the receiving node's LoRa params.
- FEM: descriptor kind none/GC1109/KCT8103L/both. For both (Heltec V4), detect GC1109 vs KCT8103L via CSD GPIO2 after powering VFEM GPIO7; GC1109 CPS GPIO46, KCT8103L CTX GPIO5; DIO2 handles path switching. Non-FEM boards skip all FEM pins. VEXT is managed only when the descriptor says so (Heltec V4 keeps it unmanaged/off). Leave FEM/LoRa powered down between cycles (`radio.sleep()`), GPIOs safe for deep sleep; board power rails are released/hold via `board_power` and radio rail pins (`SX126X_POWER_EN`, `ANT_SW`).
- TX power: `tx_power_dbm` is the requested output at the FEM antenna port (default 27 dBm, validated −9..27 dBm, matching the EU_868 limit); `fem_power_convert()` applies Meshtastic 2.7.26 `LoRaFEMInterface::powerConversion()` gain tables (GC1109: 27 dBm → 18 dBm chip; KCT8103L: 27 → 16 dBm; at 20 dBm: 9 / 7 dBm; clamp −9 dBm).
- RadioLib's two unbounded SX126x BUSY loops (`SX126x_config.cpp` calibration, `SX126x.cpp` launchMode TX ramp) are bounded to 1000 ms in vendored `components/RadioLib` (`RADIOLIB_ERR_SPI_CMD_TIMEOUT`), so a stuck SX1262 returns an error instead of hanging the cycle.
- C wrapper for `radio_init()`, `radio_tx(buf, len)` (bounded; returns error), `radio_sleep()`.

### ota.c/.h
- Enabled only when `esp_reset_reason()` ∈ {`ESP_RST_POWERON`, `ESP_RST_EXT`}; all other resets never touch BLE.
- Cold-boot window 300 s base: `ota_window_process()` keeps the window open past the base deadline while `esp_ble_ota_is_connected()` is true, up to a 600 s extension (900 s total cap); a disconnect after the base window ends it immediately, and the cap ends it even while connected. Before allocating BLE resources, `ota_window_start()` checks `config_ota_passkey_valid(cfg->ota_passkey)` (invalid → log a non-secret error and return without initializing BLE); calls `esp_ble_ota_set_passkey()` before host init; then init BT controller (release classic BT, controller init + BLE enable per Espressif example), `esp_ble_ota_recv_fw_data_callback()` + `esp_ble_ota_host_init()`; callback copies bytes into ring buffer (non-blocking/bounded); writer task uses finite ring-buffer receive waits and `esp_ota_begin`/`esp_ota_write`/`esp_ota_end`/`esp_ota_set_boot_partition`/`esp_restart()` (adapted from `examples/bluetooth/ble_ota/main/app_main.c`, Apache-2.0 attribution).
- Pairing: vendored `ble_ota` sets SMP `DISP_ONLY`, MITM, SC, no bonding/key distribution, configures the static passkey after `esp_nimble_init()` and before `nimble_port_freertos_init()`, calls `ble_gap_security_initiate()` on connect (`BLE_HS_EALREADY` benign), and requires `_AUTHEN` on all four OTA characteristics/CCCDs. No bond/NVS writes; every connection pairs again; wrong/cancelled pairing cannot reach OTA start or flash writes.
- Bounded: 60 s no-progress timeout (configurable) → `esp_ota_abort()`, clear writer/ring state. Shutdown (`ota_shutdown_bounded()`, called at window expiry and by main before any sleep): writer gets 5 s to exit and abort; NimBLE stop + deinit run in a 6 KiB helper task with a 10 s bound; on timeout/failure `ota_fatal_restart()` resets the chip (unconfirmed image rolls back; reset reason is not POWERON/EXT) instead of sleeping with BLE/a write active or deiniting a live host task. `main` starts the window only after the low-battery decision and only for a normal cold-boot cycle.
- Boot self-check: if `esp_ota_get_state_partition()` is `ESP_OTA_IMG_PENDING_VERIFY`, after the first complete normal cycle call `esp_ota_mark_app_valid_cancel_rollback()`; otherwise it stays pending and the bootloader rolls back.
- NVS untouched; no `nvs_flash_erase()`.
- Verify real API names for NimBLE stop/deinit on IDF 5.5.5 at implementation.

### main.c — orchestration
1. Init NVS (for ESP-IDF/BLE internals only; no erase), load compiled config from `config/tracker_local.h`, init state, TWDT (120 s, `trigger_panic = true`, both idle cores masked, `app_main` subscribed).
2. Determine reset cause / boot type; seed packet ID, reset low-batt count and clear charging latch and fast hold on non-deep-sleep resets.
3. Battery flavour `none`: skip measurement/protection, latch/count cleared. Otherwise measure; PC USB-host debug (`usb_serial_jtag_is_connected()`, data host only) clears low-batt state and overrides protection. Failed measurement during confirm/hibernate keeps low-power state; otherwise skip telemetry and continue. Below profile absent floor: set `battery_absent`, clear latch/count, skip telemetry/protection, continue normal timer cycle (no awake loop). Otherwise update charging latch only if `battery_charging_detect` (else force false), then low-battery state machine: confirmation / recoverable hibernation (hourly recheck, GNSS/FEM/radio/BLE off, no TX) / `HARD_OFF` permanent sleep; absent/PC-debug override clears state. Only when `cold_boot && normal_cycle` (after the decision) start the BLE OTA window (invalid ordinary config with a valid OTA passkey still opens authenticated OTA on cold boot; invalid OTA passkey suppresses only BLE OTA and normal tracking still runs if ordinary config is valid; low-battery CONFIRM/HIBERNATE/PERMANENT never opens it).
4. Wake cycle: low-battery confirmation/hibernation: set `gnss_powered_off`, skip GNSS/TX/telemetry, sleep `confirm_delay_s` or `recheck_s`; `HARD_OFF` permanent: `ota_shutdown_bounded()`, power off GNSS/FEM/radio/BLE, `esp_deep_sleep_start()` with no timer source; `NONE` (normal/recovered): GNSS fix (cold timeout and reset pulse when cold boot or `gnss_powered_off`; clear flag after init) → radiolib init/TX:
   - if valid fix: send Position; on TX success update `last_pos` in RTC; compute moved;
   - send Telemetry (unless ADC failed/absent/disabled); NodeInfo if due (heartbeat `cfg->nodeinfo_heartbeat_s`);
   - update uptime and NodeInfo timer.
5. If pending OTA image: confirm after this cycle.
6. Compute fast/slow decision and interval (300 s if enabled charging latch set, moved, or fast hold active; hold refreshed on charging/moved, otherwise expires after the 1800 s deadline; if no fix only charging and existing hold); GNSS sleep using the matching fast or slow strategy (power-down sets `gnss_powered_off`), radio sleep, hold pins; if OTA window still active wait for window expiry (bounded by base window plus connected extension, max 900 s, feeding TWDT) then `ota_shutdown_bounded()`; `esp_sleep_enable_timer_wakeup(interval * 1e6)` then `esp_deep_sleep_start()`.

Boot/reset matrix:

| Cause | BLE window | Normal cycle | Pending OTA confirm |
|---|---|---|---|
| `ESP_RST_POWERON`, `ESP_RST_EXT` | yes, 300 s | yes | yes, after first successful cycle |
| `ESP_RST_DEEPSLEEP` (timer) | no | yes | yes |
| `ESP_RST_SW` (OTA restart) | no | yes | yes |
| `ESP_RST_TASK_WDT`, `PANIC`, `INT_WDT`, `WDT`, brownout | no | yes (after peripheral init) | yes |

## 6. Error handling
- All waits bounded (NMEA fix timeout, RadioLib BUSY waits 1 s and TX timeout, OTA progress timeout, writer stop 5 s, NimBLE teardown 10 s, window timer); TWDT 120 s with panic reset covers `app_main`, OTA writer and idle tasks (fed in GNSS/OTA loops and between TX); a watchdog reset is not POWERON/EXT so no BLE window; every timer wake reaches deep sleep on error paths.
- GNSS failure → no position, telemetry still sent, interval decided by charging and any active fast hold.
- ADC failure → no telemetry, no fake values; during confirm/hibernate keep low-power state and never transmit; otherwise normal cycle with telemetry skipped. Charging latch unchanged on ADC failure.
- Radio init/TX failure → skip TX, do not update movement reference/NodeInfo sent flag; still sleep on computed interval.
- Invalid/missing config → no TX; cold boot still opens BLE window; timer wake sleeps (default interval or charging latch? use default interval).
- OTA abort/teardown as in `ota.c`; NVS never erased. RTC state validation on boot.

## 7. Security, privacy, licensing
- PSK only in gitignored `config/tracker_local.h`; compiled into the app image (approved); never in logs or committed files. `config/tracker_local.example.h` holds no secrets.
- BLE OTA requires authenticated, encrypted pairing with a reusable 6-digit static passkey compiled into the firmware (`TRACKER_OTA_PASSKEY`, never logged); no bonds/keys stored in NVS; physical reset access still gates the cold-boot window (300 s base, up to 600 s connected extension, 900 s hard cap) and only POWERON/EXT resets open it. The PIN does not provide firmware-signature verification, pairing-attempt throttling, or flash-extraction protection.
- No public MQTT; private channel only.
- Vendored Meshtastic protobuf code is GPL-3.0; project effectively GPL-3.0 if distributed. nanopb zlib, RadioLib MIT, minmea WTFPL, ble_ota Apache-2.0.

## 8. Compatibility, migration, first flash
- On-air contract: Meshtastic 2.7.26 (16-byte header, channel hash, AES-CTR nonce, protobufs, pos/telemetry/nodeinfo portnums, no signing/AEAD). Meshtastic 2.7.26 receivers accept unsigned packets. Future 2.8 Strict signing would reject (out of scope, recorded risk).
- HA: keep a stable node number/long name for entity continuity.
- First flash overwrites the current Meshtastic-fork firmware (different bootloader/partitions/app): back up current Meshtastic config first (channel name/PSK, region/preset/LoRa params, node number/names). Fill `config/tracker_local.h`, then full chip erase (`esptool erase_flash`) + flash bootloader/partition/app (or `firmware.factory.bin`); boot once. The `nvs` partition stays in the table for ESP-IDF/BLE internal data.
- Later updates via BLE OTA (`.bin` from PlatformIO build) or USB flashing; the new image carries its own compiled-in configuration and NVS is untouched.
- Reconfiguring: edit `config/tracker_local.h`, rebuild, and flash or OTA. No NVS erase, reset sequence or menuconfig.
- No valid ordinary config (e.g. PSK empty or node number 0) with a valid OTA passkey → no TX; only the authenticated cold-boot BLE OTA window. Invalid OTA passkey → no BLE OTA (normal tracking still runs if ordinary config is valid; otherwise USB recovery).

## 9. VS Code tasks (`.vscode/tasks.json`, U0)

```json
{
  "version": "2.0.0",
  "tasks": [
    { "label": "Tracker: Build", "type": "shell", "command": "pio run -e heltec_v4",
      "group": { "kind": "build", "isDefault": true }, "problemMatcher": [] },
    { "label": "Tracker: Upload", "type": "shell", "command": "pio run -e heltec_v4 -t upload", "problemMatcher": [] },
    { "label": "Tracker: Monitor", "type": "shell", "command": "pio device monitor -e heltec_v4",
      "isBackground": true, "problemMatcher": [] },
    { "label": "Tracker: Upload + Monitor", "dependsOrder": "sequence",
      "dependsOn": ["Tracker: Upload", "Tracker: Monitor"], "problemMatcher": [] },
    { "label": "Tracker: Host tests", "type": "shell", "command": "bash test/host/test.sh",
      "group": { "kind": "test", "isDefault": true }, "problemMatcher": [] },
    { "label": "Tracker: Size", "type": "shell", "command": "pio run -e heltec_v4 -t size", "problemMatcher": [] }
  ]
}
```

## 10. Ordered implementation units

- **U0 Scaffold**: `platformio.ini` (pioarduino URL pinned, `framework = espidf`, board `heltec_v4`, monitor 115200), `boards/heltec_v4.json`, `partitions.csv`, `sdkconfig.defaults` (`CONFIG_FREERTOS_HZ=1000`, 16 MB, custom partitions, NimBLE, `CONFIG_OTA_WITHOUT_SECURITY=y`, bootloader rollback), `version.txt` (`0.1.0`), root `CMakeLists.txt`, `src/CMakeLists.txt`, `src/idf_component.yml`, `.gitignore`, `.vscode/tasks.json`, `test/host/test.sh` + placeholder test. *Done*: `pio run -e heltec_v4` builds empty app; `bash test/host/test.sh` runs; `esp_app_get_description()->version` shows 0.1.0 (verify).
- **U1 Config/state**: `config/tracker_local.h` (template `config/tracker_local.example.h`), `src/config.c/.h`, `src/state.h`; compiled config load/validation (no NVS tracker config), RTC state; all defaults incl. FR-7/FR-8. *Done*: builds; defaults match `REQUIREMENTS.md`.
- **U2 Pure logic + host tests**: `battery_math.c`, `fem_power.c`, `schedule.c`, `mesh_format.c`, `mesh_frame.c`, `gnss_parse.c`, plus config validation/PSK hex+base64 tests. *Done*: 8 host suites pass (`test/host/test.sh`).
- **U3 GNSS**: `components/minmea`, `src/gnss.c/.h`. *Done*: on device valid fix in timeout, hot fix, standby & power-down strategies exercised, pins held across deep sleep.
- **U4 Radio + TX**: `components/nanopb`, `components/meshtastic_proto`, `src/radio.cpp/.h`, `src/mesh_tx.c/.h`. *Done*: receiving node gets Position + DeviceMetrics on the private channel; captured header/protobufs match 2.7.26 incl. relay_node/id; HA shows tracker + voltage.
- **U5 Wake cycle**: `src/battery.c/.h` + `src/main.c` orchestration (battery, low-batt, TX, interval, sleep, reset-reason dispatch, OTA window concurrency hook). *Done*: timer wakes end-to-end; 900/300 cadence; low-batt confirmation/permanent; no-valid-config safe.
- **U6 OTA**: `src/ota.c/.h` (ble_ota dep). *Done*: cold-boot window advertises; official ESP BLE OTA Android app flashes a `.bin`; timer/SW/WDT resets don't advertise; interruption aborts within timeout and sleeps; rollback works; NVS untouched.
- **U7 Verification/docs**: `README.md` (build, config files, flash, first migration, OTA), bench measurements recorded, final check against `REQUIREMENTS.md`.

## 11. Tests and verification (shallow)

Host (`bash test/host/test.sh`, plus `.vscode` task):
- OCV percent: Li-ion (4190→100 … 3100→0), flooded lead-acid (12650→100, 12240→50, 12145→36, 11890→0) and AGM/gel tables; endpoints/clamping, non-integer interior values, invalid table arguments; `battery_ocv_mv_for_pct()` inverse thresholds (10 %/20 % flooded 11960/12020, AGM/gel 11880/11960; Li-ion 0 %/5 % 3100/3200; 2-point custom table, invalid/non-descending/NULL inputs).
- Battery profile presets: all five flavours load (none/liion_usb/liion_solar/lead_acid_12v/agm_gel_12v), pins/ADC/OCV/charging/absent/pct fields, unknown/NULL rejected, descending tables, derived thresholds.
- Charging latch hysteresis and edge thresholds; interval decision (900/300, charging, moved, exact threshold); fast-mode hold refresh on charging/moved, persistence after a failed/no-move cycle, deadline expiry and uptime wraparound.
- FEM TX power conversion: 20 dBm → 9 / 7 dBm and 27 dBm → 18 / 16 dBm for GC1109 / KCT8103L, intermediate/max values, −9 dBm clamp.
- Move distance (~100 m) and boundary.
- Low-battery state machine: confirmation initial + 3 rechecks, recovery cancels confirmation; `PERMANENT` → hibernation marker (UINT8_MAX); readings below cutoff, between cutoff and recovery stay hibernating; exact recovery equality clears and recovers; above recovery recovers; unmarked step returns NOT_SET; absent/PC-debug clear marker; saturation/edge cases.
- Config: validation matrix for every field (channel/PSK/node identity, radio ranges, timers, profile/derived thresholds, charging detect enabled/disabled/mixed/nonzero, percent 0–95/96, recovery ordering, absent floor, recheck nonzero, hard-off; battery-disabled bypass; enums), PSK parsing (hex 2/32/64 digits or padded base64 1/16/32 bytes, bad input), `config_load()` default Li-ion profile from `test/host/config_fixture/` (secret-free) and override order/derived thresholds from `test/host/config_override_fixture/` (custom OCV before threshold derivation, all simple/advanced overrides).
- Channel hash, PSK expansion (1/16/32 bytes), nonce, 16-byte header golden bytes incl. relay_node = node & 0xFF and flags.
- Packet ID: random seed nonzero, increment, wrap skips 0.
- GNSS parser: GGA/GSA/RMC acceptance, talkers, GSA HDOP fallback, bad checksum/quality/status/date rejection, (0,0) pair rejection and recovery.
- Known-ciphertext encrypted frame (mesh_frame + OpenSSL EVP): 40-byte payload (3 CTR blocks), header/nonce/hash/AES-128 and AES-256 checks, failure paths.
- nanopb golden bytes for Position/Telemetry/NodeInfo with all `has_*` flags, negative coordinates, epoch time, HDOP/PDOP scaling.

Verification commands:
```bash
pio run -e heltec_v4
bash test/host/test.sh
pio run -e heltec_v4 -t size
pio run -e heltec_v4 -t upload
pio device monitor -e heltec_v4
```
Hardware/bench acceptance (manual, per `REQUIREMENTS.md` §7): reset matrix; OTA success/interruption/rollback with the new image's compiled config and NVS untouched; on-air reception and captured frame; charging latch at 13.0/12.8 V (12 V profiles); low-battery confirmation/hibernate/recovery bench sweep (no GNSS/TX/BLE while hibernating, hourly recheck, cold recovery timeout), `HARD_OFF` permanent sleep, absent floor on USB (no battery) and 12 V bench, PC USB debug hold; GNSS strategies; deep-sleep and ≥24 h current measurements; multi-day soak; solar/USB/power-bank field behavior.

## 12. Verification status and gaps

Automated checks passed locally (2026-12-29 battery profiles and board catalog; details in `VERIFICATION.md`): 14 host suites (`bash test/host/test.sh`, including board descriptor/selection/config-precedence and meshtastic_sync fixtures), `sync_boards.py --check`, and firmware builds for `heltec_v4`, `esp32c3_super_mini`, `heltec_v1`, `t_energy_s3_e22`, `heltec_wireless_tracker_v2`, and `chatter2` (representative Xtensa/RISC-V, 4/8/16 MB, RF95/SX1262/SX1268/LLCC68, FEM and non-FEM boards; see `VERIFICATION.md`). No hardware/serial port was available; Heltec V4 remains the only hardware target with documented behavior, and all generated boards are unverified on hardware (only the listed subset is compile-tested).

Still unverified (needs hardware/on-air):
- Official ESP BLE OTA Android/iOS app interoperability with the PIN pairing flow (system prompt, wrong/cancel PIN, reconnect), GAP name `nimble-ble-ota`, unauthenticated attribute/CCCD rejection, stall/disconnect/rollback and NVS-untouched behavior, and fault-injection of stuck BUSY/NimBLE teardown/blocked flash write.
- Hardware: reset-button reset-reason mapping, FEM auto-detect + VEXT/TX power (conducted output), L76K power sequencing/standby current/hot-fix timing/90 s recovery, GPIO hold across deep sleep, ADC accuracy, 13.0/12.8 V latch, fast-mode hold expiry, low-battery confirmation/hibernate/recovery and `HARD_OFF` sleep/absent floors/USB debug, watchdog reset matrix, all NFR-1 currents and soak.
- Receiver inputs (channel name/PSK, LoRa params, tracker node number/names) are configured in `config/tracker_local.h`; on-air reception/HA updates unverified; Meshtastic 2.8 Strict signing future risk.

Changes made after initial verification (both re-built and re-tested: 8 host suites + firmware
build passed):
- Configuration moved from Kconfig+NVS to a compiled config header at user request: settings and
  channel PSK live in gitignored `config/tracker_local.h` (template `config/tracker_local.example.h`);
  `src/config.c/.h` simplified (no NVS tracker data/schema), `src/Kconfig.projbuild` and the
  Menuconfig VS Code task removed, NVS partition retained only for ESP-IDF/BLE internals, host
  config tests updated (validation matrix + PSK hex).
- Post-review fixes (2026-12-27 code review): FEM TX power conversion (#1), bounded RadioLib BUSY
  loops (#2), bounded OTA writer/NimBLE teardown with reset fallback (#3), no OTA window on
  low-battery path + shutdown before permanent sleep (#4), TWDT panic + task subscriptions/feeds
  (#5), cold timeout after VGNSS power-off (#6), `lora_region`/`nodeinfo_heartbeat_s` config knobs
  (#7), exact OCV interpolation (#8), config/GNSS/frame/FEM host tests (#9).

## 13. References / evidence
- Hardware reference: Meshtastic `heltec_v4` variant (battery GPIO1/ADC1_CH0, ADC_CTRL GPIO37, multiplier 4.9×1.045, Li-ion OCV) and `diy/heltec_v4_12v` override (1.51 MΩ/100 kΩ divider, ~7.8 µA, clamp diodes; see `docs/hardware/12v-sense.md`).
- Meshtastic firmware tag `v2.7.26.54e0d8d`: `src/mesh/RadioInterface.h` (16-byte header), `CryptoEngine.cpp`/`CryptoEngine.h` (initNonce: packet id u64 at 0, from u32 at 8; CTR counter size 4), `Channels.cpp` (hash/PSK), `Router.cpp`/`FloodingRouter.cpp` (relay_node = last byte of node num; generatePacketId random), `SX126xInterface.cpp` (RadioLib usage), `NodeDB.cpp`, `PositionModule.cpp`, `src/platform/esp32/main-esp32.cpp` (deep sleep without timer for DELAY_FOREVER), `Power.cpp`/`PowerFSM.cpp`/`sleep.cpp` (low-battery behavior). Local fork `.pio/libdeps/heltec_v4_12v/Crypto/CTR.cpp` (`setCounterSize(4)`: big-endian increment in last 4 bytes).
- Generated protobufs: `meshtastic/firmware` tag `v2.7.26.54e0d8d` `src/mesh/generated/meshtastic/` (nanopb 0.4.9.1); meshtastic/protobufs GPL-3.0.
- RadioLib 8.0.0: `jgromes/RadioLib` (MIT), `idf_component.yml`, `CMakeLists.txt`, `src/hal/ESP-IDF/EspHal.{h,cpp}`, `examples/NonArduino/ESP-IDF` (CONFIG_FREERTOS_HZ=1000).
- `espressif/ble_ota` 0.1.18 (`esp-iot-solution/components/bluetooth/ble_profiles/esp/ble_ota`, commit `e1a8f5c3e07d17218fbefeec996520536e2d282d`, Apache-2.0), vendored in `components/ble_ota/` with local pairing/auth patch (`PATCHES.md`), example `examples/bluetooth/ble_ota/main/app_main.c`; official apps `EspressifApps/esp-ble-ota-android`, `esp-ble-ota-ios`.
- minmea: `github.com/kosma/minmea` (WTFPL).
- Installed framework: `~/.platformio/packages/framework-espidf` (5.5.5); pioarduino platform source `~/.platformio/platforms/espressif32@src-dabc7c9195e5e9fb575450207338ba15` (builder `espidf.py`, `component_manager.py`).
- Plan assessment 2026-12-27: blocking findings B1–B6 integrated into `REQUIREMENTS.md` and this design (reset-reason gate, OTA progress timeout, low_batt_mv 11890, NVS add-only migration, packet-ID seeding, relay_node byte).
- Battery profiles change 2026-12-29: `battery_profile.c/.h` flavours, `battery_ocv_mv_for_pct()`, recoverable hibernation marker (`UINT8_MAX`) with hourly battery-only rechecks, absent-floor handling instead of stay-awake hack, charging detection disabled for 1S Li-ion, AGM/gel generic curve (12.85→11.80 V; 25 % cutoff 12010 mV, 30 % recovery 12060 mV), simple config toggles (`TRACKER_BATTERY_LOW_BATT_PCT`, `TRACKER_BATTERY_HARD_OFF`) plus advanced overrides, state latch cleared on non-deep-sleep resets. Plan assessment 2026-12-29 B1–B3 integrated before implementation (state machine transitions, exact AGM/gel table, validation/override order and 0/0 charging disable). Local `config/tracker_local.h` migrated to `"lead_acid_12v"` (hardware equivalent; intentional policy change from 0 % permanent to 25 % cutoff / 30 % recovery hourly recheck; `LOW_BATT_PCT 0` + `HARD_OFF 1` reproduces the old policy). Tests: 11 host suites; firmware build PASS. Hardware items remain unverified (see `VERIFICATION.md`).
- Wake interval change 2026-12-30: sticky fast-mode hold for 1800 s after the last charging/movement sample in RTC (`fast_hold_until_s`, RTC state version 3) so failed GNSS fixes or a single sub-threshold cycle do not fall back to 900 s; 12 V charging latch thresholds lowered to 13000/12800 mV for outboard charging. Tests: fast-hold host cases added; 14 host suites PASS; firmware build PASS.
- Board catalog change 2026-12-29: `tools/meshtastic_sync/sync_boards.py` imports Meshtastic v2.7.26 (`v2.7.26.54e0d8d`) ESP GPS board descriptions from a local checkout + resolved PlatformIO config; generated `boards/meshtastic/` (`manifest.json`, `boards_generated.h`, `envs.ini`, partitions, sdkconfig defaults) and `boards/mst_*.json`; hand-edited `boards/meshtastic/overrides.json` (Heltec V4 VEXT unmanaged, compile-tested tiers). Firmware board layer (`src/board.c/.h`, `board_power.c/.h`) drives GNSS/radio/FEM/rails/battery from the selected descriptor; `TRACKER_BOARD_INDEX` selects the build board (default 0 = `heltec_v4`). 65 upstream ESP GPS envs canonicalize to 51 boards: 38 supported (descriptor generated) and 13 catalog-only with blockers (PMU/gauge/expander/`variant.cpp` hooks/unresolved symbols). Approved revised plan blockers B1–B7 integrated: canonical dedupe only when hardware fields match, fail-closed extraction, explicit support tiers (catalog-only, unverified, compile-tested, bench-tested, low-power-verified, ota-verified), embedded periodic-agent brief `tools/meshtastic_sync/AGENT_BRIEF.md`; no hardware verification was possible here, only Heltec V4 has documented target hardware. Tests: 14 host suites (board invariant/selection/config precedence, sync fixtures); builds PASS for `heltec_v4`, `esp32c3_super_mini`, `heltec_v1`, `t_energy_s3_e22`, `heltec_wireless_tracker_v2`, `chatter2`; `--check` PASS. Other boards remain hardware-unverified (see `VERIFICATION.md`).
