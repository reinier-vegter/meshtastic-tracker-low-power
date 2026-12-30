# Verification record

Date: 2026-12-27 (updated after code review, the move of tracker config from Kconfig/NVS to
compiled repo files, and BLE OTA pairing authentication). Scope: firmware implementation of all
OpenChamber implementation todos (T1–T13) against `REQUIREMENTS.md` and `DESIGN.md`, including the
post-review corrections and OTA auth changes below. No hardware was connected in this environment
(no serial device under `/dev/ttyUSB*` or `/dev/ttyACM*`), so hardware, on-air, OTA-app and power
measurements remain unverified here and are listed below.

## Automated checks run

| Check | Command | Result |
|---|---|---|
| Host unit tests | `bash test/host/test.sh` | PASS — 14 suites (2026-12-29): battery_math, battery_profile, fem_power, schedule, config, config_override, mesh_format, gnss_parse, mesh_frame, ota_window, board, board_selection_config, meshtastic_sync, mesh_payload |
| Firmware build | `$HOME/.venvs/pioarduino/bin/pio run -e heltec_v4` | PASS (2026-12-29) — ESP-IDF 5.5.5, pioarduino 55.03.312; firmware.bin 697,360 bytes; total image 697,233 bytes; Flash 10.6 % (696,801 / 6,553,600); RAM 6.8 % (22,432 / 327,680 static); DIRAM 115,215 (33.71 %); IRAM 16,384 (100 %); RTC FAST 132 B, RTC SLOW 68 B; compiled local `components/ble_ota/src/nimble_ota.c` |
| Board catalog check | `python3 tools/meshtastic_sync/sync_boards.py --source /tmp/opencode/meshtastic_2726 --pio-json /tmp/opencode/meshtastic_2726_config.json --check` | PASS — deterministic catalog up to date: 65 upstream ESP GPS envs → 51 canonical boards (38 supported, 13 catalog-only) |
| Generated board builds | `$HOME/.venvs/pioarduino/bin/pio run -e <board>` for `esp32c3_super_mini`, `heltec_v1`, `t_energy_s3_e22`, `heltec_wireless_tracker_v2`, `chatter2` | PASS (2026-12-29) — ESP32/RISC-V, 4/8/16 MB, RF95/SX1262/SX1268/LLCC68, FEM KCT8103L and non-FEM; firmware.bin 676,448–730,448 bytes (listed in board catalog section) |
| Compiled config | `config/tracker_local.h` (gitignored local config, copied from `config/tracker_local.example.h`; host check reports `config_is_valid() == true` and a valid OTA passkey) | `config_load()` populates from compiled macros; no `CONFIG_TRACKER_*` in sdkconfig; `OTA_WITHOUT_SECURITY=y`, `NIMBLE=y`, `CONFIG_BT_NIMBLE_STATIC_PASSKEY=y`, `CONFIG_BT_NIMBLE_NVS_PERSIST` off, `CONFIG_BT_NIMBLE_SM_SC=y`, `FREERTOS_HZ=1000`, rollback enabled |
| Static checks | grep | No `nvs_flash_erase()` in `src/`; no tracker config in NVS (`src/config.c` has no NVS calls); config/TX logs contain no PSK or OTA passkey; RadioLib and ble_ota are vendored with local patches (`components/RadioLib/PATCHES.md`, `components/ble_ota/PATCHES.md`); `src/idf_component.yml` has no `espressif/ble_ota` dependency |

Not run: `pio run -t upload`, `pio device monitor`, on-device checks, OTA app transfer, bench measurements.

### Host test coverage

- `test_battery.c`: exact 11 OCV points for Li-ion (4190→100 … 3100→0), flooded lead-acid
  (12650→100 … 11890→0) and AGM/gel (12850→100 … 11800→0), clamping, Meshtastic 2.7.26 full
  interpolation then truncate (e.g. 12240→50, 12145→36, 12169→39, 12239→49, 11959→9), invalid
  table arguments, `battery_ocv_mv_for_pct` endpoints/interior/10 %/20 %/5 %/two-point table/invalid
  inputs, charging latch hysteresis and strict threshold edges.
- `test_battery_profile.c`: all five flavours load, unknown/NULL rejected, hardware/OCV/charging/
  absent/pct/policy defaults, strictly descending tables, Li-ion derived 3100/3200 mV, flooded
  11960/12020 mV, AGM/gel 11880/11960 mV.
- `test_fem_power.c`: Meshtastic 2.7.26 Heltec V4 gain tables: 20 dBm → 9 dBm GC1109 / 7 dBm
  KCT8103L, 27 dBm → 18/16 dBm, table edges (22 dBm → 11/9, 14 → 3/1, 10 → −1, 8 → −5), −9 dBm
  clamp, unknown FEM passthrough.
- `test_schedule.c`: haversine distance (0, ~100 m, east-west scaling), strict `>` movement
  boundary, all interval combinations (900/300, charging/moved), fast-mode hold refresh on
  charging/moved, persistence across no-move cycles, exact deadline expiry, uptime wrap and NULL
  safety, low-battery confirm sequence
  (initial + 3 low re-checks), recovery cancels count, confirm_count=0, cutoff equality, counter
  saturation; hibernation marker set/is/step: below cutoff and between cutoff/recovery stay, exact
  recovery equality clears and recovers, above recovery recovers, NOT_SET without marker, NULL
  count safety, absent/debug clear.
- `test_config.c` (stubs `esp_err.h`/`esp_log.h`, fixture `test/host/config_fixture/`):
  valid base config accepted; invalid-config matrix (channel, PSK lengths, node, names, frequency,
  bandwidth, SF/CR, preamble, TX power, hop, region, intervals, heartbeat, battery GPIO/ADC
  channel/control pin/attenuation/multiplier/OCV table, charging detect/threshold/mixed pairs,
  percent 0-95/96, cutoff/recovery ordering, absent floor, recheck nonzero, confirm count/delay,
  OTA/GNSS timeouts, enums; battery-disabled config bypasses battery validation; PSK parse
  accepts hex (2/32/64 digits) and padded base64 (1/16/32 bytes) and rejects bad
  lengths/characters/padding/NULL; `config_ota_passkey_valid()` boundaries
  0/99999/100000/999999/1000000/UINT32_MAX; `config_is_valid()` ignores OTA passkey validity;
  `config_load()` default `liion_usb` profile fields and derived 3100/3200 mV thresholds.
- `test_config_override.c` (fixture `test/host/config_override_fixture/`): profile → override
  order with custom two-point OCV table, percent 25, all hardware/ADC/charging/absent/recheck/
  hard-off/confirm overrides and derived 11500/11600 mV thresholds; fixture headers are
  secret-free so tests never depend on the gitignored local config.
- `test_mesh_format.c`: golden 16-byte header (flags 0x63 for hop 3, 0xE7 for hop 7, relay_node
  = from & 0xFF, next_hop 0), nonce bytes, channel hash for `LongFast` with alias 1 and 16-byte key,
  PSK expansion (alias 1/2/255, 16-byte, 32-byte, 15→16 pad, 17→32 pad, invalid 0/33), packet ID
  seed/next/wrap skipping 0.
- `test_gnss_parse.c`: GGA/GSA/RMC acceptance, GSA HDOP fallback, GN talker, bad checksum / quality 0
  / status V / missing date rejection, invalid (0,0) pair rejected and following good pair accepted,
  altitude/sats/epoch/DOP expectations.
- `test_mesh_frame.c` (OpenSSL EVP as independent AES-CTR): known-ciphertext frame with 40-byte
  payload (3 CTR blocks; covers second/third block), header/hash/nonce/AES-128 verified byte-for-byte,
  AES-256 path, and failure paths (CTR error, empty PSK, oversized payload, small output buffer).
- `test_mesh_payload.c`: nanopb decode round-trips for Position (positive/negative coordinates, all
  DOP fields, sats, time/timestamp), Telemetry (with/without time, voltage/percent/uptime), NodeInfo
  (`!12345678`, names, hw_model 110), plus hardcoded golden bytes for one Position, Telemetry and
  NodeInfo Data envelope.

## Requirement status

| Requirement | Implementation | Verification here | Hardware/app check still required |
|---|---|---|---|
| FR-1 single wake/sleep cycle | `src/main.c` one sequential cycle; timer wake only | Build PASS | Wake cadence, actual deep-sleep entry |
| FR-2 GNSS L76K | `src/gnss.c/.h`, `gnss_parse.c/.h`, minmea; UART1 9600 TX38/RX39, GPIO34/40/42; standby + power-down; recovery after VGNSS power-off uses cold timeout (`gnss_powered_off` RTC flag) | Host parser tests PASS; build PASS | Fix timing/hot start, 60–90 s recovery fix, pin hold across deep sleep, standby current, no-fix path |
| FR-3 Position uplink | `src/mesh_format.c`, `mesh_frame.c`, `mesh_payload.c`, `mesh_tx.c`; 16-byte header, AES-CTR, Data/Position protobuf | Host golden format/frame/payload tests PASS; build PASS | Receiving node decrypts/accepts Position on the channel; HA device tracker update; conducted TX power |
| FR-4 Telemetry/NodeInfo | `src/mesh_payload.c` DeviceMetrics (battery level/voltage, uptime_seconds) + NodeInfo hw_model 110; `main.c` per-wake telemetry, cold-boot + configurable heartbeat (`nodeinfo_heartbeat_s`, default 86400 s) via RTC uptime | Host decode/golden + config tests PASS; build PASS | HA battery/uptime entities + node identity continuity |
| FR-5 battery/charging latch | `src/battery_profile.c` flavours (`none`, `liion_usb`, `liion_solar`, `lead_acid_12v`, `agm_gel_12v`) with bundled pins/ADC/OCV/charging/absent/policy; `config.c` profile → overrides → validate → derive thresholds; Li-ion charging detect disabled (0/0), 12 V 13.0/12.8 V; `battery_math.c` OCV percent + `battery_ocv_mv_for_pct`; 15-sample avg curve-fit calibration; `TRACKER_BATTERY_LOW_BATT_PCT`, `TRACKER_BATTERY_HARD_OFF` toggles | Host battery/profile/config/override tests PASS | Real ADC readings on Li-ion and 12 V divider, divider calibration, charging latch thresholds, solar/USB/power-bank behavior |
| FR-6 wake interval/movement | `src/schedule.c` + `main.c`; 300 s charging/moved or within the 1800 s RTC fast hold (state v3), else 900 s; reference updated only after Position TX success | Host tests PASS; build PASS | Cadence with real GNSS and charging |
| FR-7 low-battery protection | `src/schedule.c` + `main.c`; profile cutoff (Li-ion 0 % = 3100, flooded 10 % = 11960, AGM/gel 10 % = 11880 mV), recovery +5 % Li-ion / +10 % 12 V (3200/12020/11960 mV), 4 low samples (initial + 3×60 s), confirmation cancel; default recoverable hibernate with marker `UINT8_MAX`, hourly battery-only recheck, no GNSS/TX/BLE, recovery normal cycle with cold GNSS timeout; failed measurement keeps state; absent/PC-debug override; `TRACKER_BATTERY_HARD_OFF` permanent no-wakeup sleep; OTA window blocked on low paths; `ota_shutdown_bounded()` before permanent | Host state-machine + config tests PASS; build PASS | Bench voltage sweep, confirmation/hibernate timing and current, no TX on failed measurement, `HARD_OFF` no-timer wake, absent/USB-debug overrides, recovery cold timeout |
| FR-8 cold-boot BLE OTA window | `src/ota.c/.h` + `main.c`; gate only `ESP_RST_POWERON`/`ESP_RST_EXT`; 300 s window concurrent with normal cold-boot cycle (started only on `normal_cycle`); OTA passkey checked before BLE init; `esp_ble_ota_set_passkey()` before host init; vendored ble_ota requires authenticated pairing (`_AUTHEN`, static passkey, no bond); 60 s progress abort; writer exit bound 5 s; NimBLE stop/deinit in helper task bound 10 s; failure → bounded reset; TWDT 120 s panic feeds loops | Host passkey boundary tests PASS; build PASS (`STATIC_PASSKEY=y`) | Reset matrix on hardware, official ESP BLE OTA app PIN flow/upload, unauthenticated rejection, wrong/cancel PIN, reconnect prompts, interrupted transfer/stall/blocked-write, timer wake BLE off |
| FR-9 OTA safety | Two OTA partitions + rollback in `sdkconfig.defaults`; `ota_confirm_if_pending()` after cycle; new image carries compiled config; no NVS erase in code | Build PASS; code inspection | Actual rollback/unconfirmed image, NVS untouched across OTA |
| FR-10 config files | `config/tracker_local.h` (gitignored, compiled in; template `config/tracker_local.example.h`) holds all settings including PSK and `TRACKER_OTA_PASSKEY`; `src/config.c` loads/validates at boot, separate OTA passkey validator, no NVS tracker config; PSK/PIN never logged/committed; `lora_region` label and `nodeinfo_heartbeat_s` present | Host config tests PASS; build PASS | Rebuild/reflash/OTA reconfigure on target, real PSK/PIN load, invalid-PIN no-BLE path, valid-PIN invalid-config recovery path |
| NFR-1 energy | Deep sleep, GNSS standby, radio sleep/FEM off, RTC retention; no wakeup sources except timer/cold boot | Not measurable here | ≥24 h current measurement, sleep current ≤50 µA goal |
| NFR-2 timing | GNSS timeouts 60/90 s, interval logic, OTA window/timeout bounds | Host logic tests; build | Measured fix/TX timings |
| NFR-3 reliability | RadioLib BUSY loops bounded (1 s) in vendored component; OTA writer/NimBLE teardown bounded with reset fallback; TWDT 120 s, panic reset, main + OTA writer subscribed and fed at progress points; GNSS loop feeds TWDT; RTC validation; permanent sleep; rollback | Build PASS; code inspection; host fault-logic unit tests absent | Fault injection: stuck BUSY, stalled NimBLE, blocked OTA write, watchdog reset matrix |
| NFR-4 compatibility | Meshtastic 2.7.26 header/crypto/protobufs; Espressif BLE OTA profile (vendored 0.1.18 with auth patch); standalone ESP-IDF; FEM gain conversion matches 2.7.26 | Host wire/frame/payload/FEM tests PASS; build PASS | On-air reception, official BLE OTA app PIN pairing/upload, measured conducted output |
| NFR-5 security/privacy | PSK and OTA PIN only in gitignored `config/tracker_local.h` (compiled into app image); BLE only cold-boot window; OTA authenticated pairing with static passkey, no bonds in NVS, `_AUTHEN` GATT permissions; no public MQTT | Code inspection/static grep; host passkey boundary tests | Physical test of reset-button-only window, Android PIN prompt/wrong PIN/unauthenticated access, no PIN in logs |
| NFR-6 maintainability | Modules (pure host-testable parser/math/framing/payload/FEM tables), single config struct, version.txt 0.1.0, 8 host suites | Host tests + build PASS | — |

## Code review corrections (2026-12-27)

Findings from the independent review and their resolutions:

1. **FEM TX gain** — `src/fem_power.c/.h` ports Meshtastic 2.7.26 `powerConversion()` tables
   (GC1109 / KCT8103L); `radio.cpp` uses the converted chip power and clamps at −9 dBm; host tests
   cover 20 dBm → 9/7 dBm and 27 dBm → 18/16 dBm. Conducted output still needs measurement.
2. **Unbounded SX1262 BUSY waits** — RadioLib 8.0.0 vendored into `components/RadioLib/`; calibration
   and TX PA-ramp BUSY loops now time out after 1000 ms with `RADIOLIB_ERR_SPI_CMD_TIMEOUT`
   (`PATCHES.md`); `radio_init()` fails fast, `radio_tx()` returns error; main still reaches sleep.
3. **Unbounded OTA teardown / sleep with writer** — `ota_shutdown_bounded()` waits ≤5 s for writer
   exit (aborts partial image), runs `nimble_port_stop()` + `nimble_port_deinit()` in a helper task
   with a 10 s bound, and calls `ota_fatal_restart()` on stall/failure; never deinits under a live
   host task and never sleeps with BLE/writer active.
4. **Permanent low-battery bypassing OTA teardown** — OTA window now starts only on
   `cold_boot && normal_cycle` after the low-battery decision; permanent path additionally calls
   `ota_shutdown_bounded()` before powering down/sleeping.
5. **Watchdog not covering app_main/writer** — TWDT 120 s, `trigger_panic = true`, both idle cores
   masked; `app_main` and OTA writer subscribed; WDT fed in GNSS loop, OTA window loop, teardown
   waits, writer loop and between TX steps.
6. **GNSS recovery hot timeout after VGNSS power-off** — RTC state v2 `gnss_powered_off` flag; any
   cycle that powers VGNSS off (low-battery confirmation, invalid config) sets it, and the next valid
   cycle uses the 90 s cold timeout until `gnss_init()` clears it.
7. **Missing configuration knobs** — added `TRACKER_LORA_REGION`/`lora_region` (default `EU_868`,
   label only; explicit radio parameters drive the SX1262) and
   `TRACKER_NODEINFO_HEARTBEAT_S`/`nodeinfo_heartbeat_s` (default 86400 s, used by `main.c`). These
   now live in `config/tracker_local.h`; the Kconfig/NVS mechanism was later replaced by compiled
   config files.
8. **OCV interpolation rounding** — `battery_math.c` now computes the full interpolation before the
   single truncation like Meshtastic 2.7.26; 12145 mV → 36 %; tests updated.
9. **Host test coverage** — added `test_config.c` (invalid-config matrix/PSK hex+base64),
   `test_mesh_frame.c` (known-ciphertext 40-byte frame via OpenSSL EVP, 3 CTR blocks),
   `test_gnss_parse.c`, `test_fem_power.c`.

## BLE OTA authentication change (2026-12-27)

Plan assessment B1/B2 integrated before implementation:

- `ble_ota` 0.1.18 vendored to `components/ble_ota/` (removed from `src/idf_component.yml`);
  `PATCHES.md` records upstream commit and local changes. Clean build selected local component.
- `TRACKER_OTA_PASSKEY` added to example/local config, `tracker_config_t`, `config_load()`;
  `config_ota_passkey_valid()` is separate from `config_is_valid()` so an invalid PIN disables only
  BLE OTA and does not disable ordinary tracking. `ota_window_start()` validates before BLE init
  and passes the PIN via `esp_ble_ota_set_passkey()` before `esp_ble_ota_host_init()`.
- Vendored NimBLE setup uses `BLE_SM_IO_CAP_DISP_ONLY`, `sm_mitm=1`, `sm_sc=1`, `sm_bonding=0`,
  no key distribution, `ble_sm_configure_static_passkey()` after `esp_nimble_init()` and before
  `nimble_port_freertos_init()`, and `ble_gap_security_initiate()` on connect with
  `BLE_HS_EALREADY` treated as benign. A post-init static-passkey failure calls
  `nimble_port_deinit()` before returning so NimBLE is not left partially initialized.
  `_AUTHEN` + `NOTIFY_INDICATE_AUTHEN` flags added while keeping base READ/WRITE/INDICATE flags.
  `CONFIG_BT_NIMBLE_STATIC_PASSKEY=y` in `sdkconfig.defaults`; `CONFIG_OTA_WITHOUT_SECURITY=y`
  kept (profile selection).
- Checks run: `bash test/host/test.sh` PASS (8 suites, including passkey boundaries);
  `$HOME/.venvs/pioarduino/bin/pio run -e heltec_v4` PASS (sdkconfig regenerated; local
  `components/ble_ota` compiled; `CONFIG_BT_NIMBLE_STATIC_PASSKEY=y`, `NVS_PERSIST` off).
- Not run: hardware pairing/OTA, wrong/cancel PIN, unauthenticated characteristic/CCCD access,
  reconnect prompts, Android stale-bond behavior, log scan on target, iOS.

## Unverified hardware and on-air checks (must be done on hardware)

1. **Bench power/GNSS**: deep-sleep current, GNSS standby vs power-down current, hot-start fix time
   (standby) and cold fix time, GPIO hold levels across deep sleep, ADC readings at known battery
   voltages against the OCV table, charging latch at 13.0 V/12.8 V with a bench supply.
2. **Reset matrix and watchdog**: power-on and reset-pin boot advertise BLE for ~300 s; timer wake,
   `esp_restart()`, task watchdog/panic and brownout do not enable BLE; pending OTA image confirms
   after one successful normal cycle or rolls back; induced main-loop/writer hangs reset within the
   watchdog/teardown bounds.
3. **Low-battery / GNSS recovery / profiles**: bench sweep for Li-ion (3100/3200 mV), flooded
   (11960/12020 mV) and AGM/gel (11880/11960 mV): first sample plus three 60 s re-checks skip
   GNSS/TX; transient recovery cancels confirmation; persistent low enters hibernation (no
   GNSS/TX/BLE) with hourly battery-only rechecks; readings between cutoff and recovery stay
   asleep; at/above recovery a normal cycle resumes with the 90 s cold timeout; failed measurement
   during confirm/hibernate never transmits; `TRACKER_BATTERY_HARD_OFF=1` permanent sleep has no
   timer wake; reset with restored voltage resumes; absent floors (Li-ion 2600 mV / 12 V 6000 mV)
   skip telemetry/protection and keep normal timed cycles; PC USB host holds console awake and
   ignores protection; dumb 5 V supply/power bank does not trigger debug hold; 13.0/12.8 V
   charging latch and charging-disabled Li-ion (movement-only fast interval); solar recovery and
   AGM/gel field percentages remain bench/field checks.
4. **On air**: a Meshtastic 2.7.26 receiver gets Position/Telemetry/NodeInfo on the
   private channel; frames match 2.7.26 including `relay_node = node & 0xFF`, unique packet IDs across
   resets, and AES-CTR decrypts; Home Assistant shows the tracker and battery sensors; measured
   conducted/radiated output matches configured `tx_power_dbm` on both FEM revisions.
5. **OTA**: official Espressif ESP BLE OTA Android app prompts for the 6-digit PIN via Android's
   system pairing dialog and uploads a `.bin` in the cold-boot window; connection reports
   encrypted/authenticated, not bonded; wrong/cancelled PIN never starts OTA or writes flash;
   unauthenticated writes to 0x8020/0x8022/0x8023, read of 0x8021, and CCCDs on all four
   characteristics are rejected; reconnect prompts again; no PIN in logs; stale Android bond
   behavior/Forget device documented; disconnect mid-transfer aborts within 60 s, keeps the previous
   image bootable, stops BLE and reaches deep sleep at window expiry; stalled NimBLE stop/writer
   returns via bounded reset; failed image rolls back; the new image runs with its own compiled-in
   config and NVS is untouched; invalid PIN disables only BLE OTA (normal tracking continues) and
   invalid ordinary config with valid PIN still offers authenticated OTA. iOS not tested.
6. **Soak**: several days on battery, verifying 900 s default / 300 s charging-or-moved
   cadence and the 30-minute fast hold after activity, no unexpected wakeups, and charger idle
   draw (out of firmware scope).

## Required user inputs before on-air validation

- Private channel name and PSK: fill in `config/tracker_local.h` (PSK accepts hex or Meshtastic base64).
- BLE OTA PIN: `TRACKER_OTA_PASSKEY` in `config/tracker_local.h` must be 6 digits (100000–999999);
  local config now has a generated PIN (not logged in firmware; change if desired before flashing).
- Receiving node LoRa parameters: match the receiver (example defaults: EU_868 custom preset 62.5 kHz,
  SF 7, CR 5, Frequency Override 869.618 MHz, TX power 27 dBm, hop limit 3, slot 4 overridden) plus
  Meshtastic sync word 0x2B / preamble 16.
- Tracker node number, long name and short name (use stable values for HA continuity).

## Battery profile change (2026-12-29)

User request: cover battery/power options properly (0 % sleep, absent 6 V hack, Li-ion on USB,
solar charging on Heltec, AGM/gel) with Meshtastic-like selectable flavours, default deep sleep at
10 % for chemistries sensitive to deep discharge, and an emphasis on ease of use (flavours/toggles
in config, optional overrides instead of many raw values).

- Files changed: `src/battery_profile.c/.h` (new), `src/battery_math.c/.h`,
  `src/config.c/.h`, `src/schedule.c/.h`, `src/state.c`, `src/main.c`, `src/CMakeLists.txt`,
  `config/tracker_local.example.h`, local `config/tracker_local.h` (migrated to
  `TRACKER_BATTERY_TYPE "lead_acid_12v"` with intentional 10 %/20 % recoverable policy change),
  `test/host/test.sh`, `test_battery.c`, `test_schedule.c`, `test_config.c`,
  `test_battery_profile.c` + two fixtures, `test_config_override.c`, `REQUIREMENTS.md`,
  `DESIGN.md`, `README.md`, `docs/hardware/12v-sense.md`, `AGENTS.md`.
- Plan assessment findings B1–B3 integrated before implementation: explicit persistent
  hibernation state machine (marker `UINT8_MAX`, failed-measurement rule, absent/PC-debug override,
  cold recovery timeout), concrete AGM/gel curve with exact 10 %/20 % thresholds, validation order
  (profile → overrides → validate OCV/percent → derive cutoff/recovery → validate relations) and
  `0/0` charging-disable contract.
- Checks run (2026-12-29): `bash test/host/test.sh` PASS (11 suites); firmware build
  `$HOME/.venvs/pioarduino/bin/pio run -e heltec_v4` PASS. No hardware tests run here.
- Behavior changes recorded: `"none"` replaces `TRACKER_BATTERY_ENABLE`; profile strings replace
  raw battery blocks; Li-ion charging detection off by default; absent battery no longer holds the
  device awake forever; 12 V/AGM-gel low-battery default is 10 % cutoff / 20 % recovery with
  hourly rechecks; `HARD_OFF=1` retains permanent deep sleep; `TRACKER_BATTERY_LOW_BATT_MV`
  removed (use percent/profile); stale charging latch is cleared on non-deep-sleep resets.
- Unverified hardware items added to the bench matrix above: no-battery ~2.2 V reading and absent
  floor, 12 V absent floor ambiguity with severe over-discharge, solar recharge and power-bank
  auto-shutoff behavior, real AGM/gel percentages, 13.0/12.8 V heuristic, hibernate/recheck
  current and no-transmit behavior, HARD_OFF wake behavior.

## Board catalog change (2026-12-29)

User request: let the firmware borrow board variants from upstream Meshtastic (v2.7.26) so more
ESP GPS boards are buildable, with a fully embedded checked-in import and a periodic embedded agent
sync command (no build-time upstream fetch, no submodule).

- Files changed/added: `tools/meshtastic_sync/sync_boards.py` and `AGENT_BRIEF.md`;
  `boards/meshtastic/` generated `manifest.json`, `boards_generated.h`, `envs.ini`,
  `partitions_{4,8,16}mb.csv`, `sdkconfig.<id>.defaults`, plus hand-edited `overrides.json`;
  generated `boards/mst_*.json`; `src/board.c/.h`, `src/board_power.c/.h`; descriptor-driven
  `src/radio.cpp`, `src/gnss.c/.h`, `src/config.c/.h`, `src/battery.c`,
  `src/battery_profile.c/.h`, `src/main.c`, `src/CMakeLists.txt`, `platformio.ini`; tests
  `test/host/test_board.c`, `test_board_index.c`, `test_board_custom.c`, `test_board_no_adc.c`,
  `test_meshtastic_sync.py`, `test.sh`, `test_battery_profile.c`, `test_config.c`,
  `test_mesh_payload.c`; docs `REQUIREMENTS.md`, `DESIGN.md`, `README.md`, `VERIFICATION.md`,
  `AGENTS.md`, `config/tracker_local.example.h`, `.gitignore`.
- Catalog extraction (local checkout of Meshtastic `v2.7.26.54e0d8d`, commit recorded from the tag
  suffix `54e0d8d` because the checkout has no `.git`): 65 upstream ESP GPS envs canonicalize to 51
  boards: 38 supported descriptors and 13 catalog-only with blockers (PMU AXP192/AXP2101, BQ27220
  gauge, IO expanders, `variant.cpp` hooks, unresolved symbols). Heltec V4 remains index 0 with
  `vext_managed=false`; canonical `heltec_v4` descriptor parity is host-tested.
- Board selection: compile-time `TRACKER_BOARD_INDEX` passed by generated `boards/mst_*.json`
  (`-DTRACKER_BOARD_INDEX=<n>` + `-DSDKCONFIG_DEFAULTS=...`); default 0 = Heltec V4. Battery
  precedence tested: board descriptor wiring/custom OCV, explicit 12 V flooded/AGM-gel wiring,
  user overrides last, no-ADC board requiring `"none"`.
- Checks run (2026-12-29): `sync_boards.py --check` PASS; `bash test/host/test.sh` PASS (14
  suites); builds PASS on current tree for `heltec_v4` (firmware.bin 697,360 bytes),
  `heltec_wireless_tracker_v2` (697,360), `t_energy_s3_e22` (697,360),
  `esp32c3_super_mini` (730,448), `chatter2` (676,544), and `heltec_v1` (676,448).
  `compile-tested` tier recorded for those six boards in `overrides.json`/`manifest.json`; all
  other supported boards remain `unverified`. No hardware tests run here.
- Support tiers / blockers: manifest has `catalog-only`, `unverified`, `compile-tested`,
  `bench-tested`, `low-power-verified`, `ota-verified`; no board advanced beyond
  `compile-tested`. Generated descriptors carry unverified hardware behavior (radio/FEM pins,
  rail polarities, GNSS reset/standby polarity, ADC calibration, reviewed custom OCV/absent heuristics,
  e.g. absent floor derived as `(min OCV point - 500 mV) * cells`); Heltec V4 descriptor is the
  only one protected by existing behavior parity tests and manual override. Upstream Meshtastic
  board definitions are GPL-3.0 (provenance recorded in `manifest.json` and generated headers).
- Approved revised plan blockers B1–B7 integrated: canonical dedupe only when hardware fields
  match, fail-closed extraction to blockers instead of guessed pins, explicit support tiers,
  fully embedded periodic-agent brief, Heltec V4 VEXT/parity preservation, 4 MB OTA partition
  table for 4 MB boards, and generated descriptor sanity/invariants covered by tests.
- Unverified hardware items added for generated boards: every board other than the Heltec V4
  target's existing checks (which themselves remain hardware-unverified here): GNSS pin
  polarity/standby/reset behavior, radio probing/TCXO retry on real RF modules, FEM detect/rail
  sequencing, ADC attenuations/calibration, OCV curves and absent floors, deep-sleep rail holds
  and currents, BLE/OTA on non-S3 targets. Periodic sync run not scheduled here (embedded brief
  provided; requires the user's scheduler/agent setup).

## Wake interval change (2026-12-30)

User request: fewer updates than expected while moving with the outboard charging.

- Fast-mode hold in RTC: added `fast_hold_until_s` (`TRACKER_RTC_VERSION` 3) and
  `schedule_fast_hold_update()`; charging or movement refreshes the deadline to
  `uptime_s + 1800 s` (`SCHEDULE_FAST_HOLD_S`), and the hold keeps 300 s after a failed fix or
  sub-threshold cycle instead of dropping to 900 s. Changed `src/schedule.c/.h`,
  `src/state.c/.h`, `src/main.c`, `test/host/test_schedule.c`, `REQUIREMENTS.md` FR-6,
  `DESIGN.md`, `README.md`, `AGENTS.md`.
- 12 V charging latch thresholds lowered from 13200/13000 mV to 13000/12800 mV in
  `src/battery_profile.c` for outboard charging; tests/docs updated.
- Checks run (2026-12-30): `bash test/host/test.sh` PASS (14 suites, including new fast-hold
  cases); `$HOME/.venvs/pioarduino/bin/pio run -e heltec_v4` PASS (total image 697,333 bytes;
  Flash 10.6 %, RAM 6.8 %). No hardware/field tests run here.
- Unverified on hardware: live outboard charging voltage against the 13.0/12.8 V thresholds,
  field cadence with the 1800 s hold after a missed fix, and the one-time RTC state reset when
  upgrading from state version 2.

## Uptime telemetry change (2026-12-30)

User request: add uptime to the GPS ping so the receiving Meshtastic end understands it.

- Meshtastic `Position` has no uptime field; the standard field is
  `DeviceMetrics.uptime_seconds` (tag 5) inside `TELEMETRY_APP`, which Meshtastic/Home Assistant
  display as device uptime. Added it to `mesh_telemetry_input_t` (`mesh_payload.c/.h`) and passed
  `g_rtc_state.uptime_s` through `meshtx_send_telemetry()` from `main.c`; updated golden/decode
  tests in `test/host/test_mesh_payload.c` and docs.
- Checks run (2026-12-30): `bash test/host/test.sh` PASS (14 suites);
  `$HOME/.venvs/pioarduino/bin/pio run -e heltec_v4` PASS.
- Unverified on hardware: after flashing, the Meshtastic node/Home Assistant should expose a
  device uptime telemetry value; uptime is the RTC sleep-time accumulator plus no active-cycle
  time and resets only when RTC state is reset.

## Known limitations / risks

- Hardware-specific behaviors above are unverified because no board or serial port was available.
- Generated board descriptors are extracted from Meshtastic 2.7.26 variant/platformio definitions
  without hardware verification; pins, polarities, ADC calibration, OCV/absent heuristics, rail/FEM
  sequencing and deep-sleep behavior may need correction on actual boards. Only Heltec V4 parity is
  protected by tests and the reviewed `overrides.json` entry.
- RadioLib is locally patched (two BUSY-timeout hunks); re-vendoring upstream requires reapplying
  `components/RadioLib/PATCHES.md`.
- FEM GPIO46 pad hold is unsupported on ESP32-S3 (logged and skipped), so GC1109 CPS leakage/current
  in deep sleep needs bench measurement; KCT8103L disables its rail. VEXT (GPIO36) is left untouched;
  verify it is not needed for TX.
- `lora_region` is a validated/recorded label; it does not enforce region frequency or power limits
  beyond the explicit settings and the configured TX power table.
- `config/tracker_local.h` (gitignored) must be filled with the channel name/PSK, node identity and
  radio settings before flashing for real use. Config changes are active only after rebuild and
  flash/OTA; the PSK is compiled into the app image.
- BLE OTA requires a reusable 6-digit static PIN; it is not firmware-signature verification, has no
  pairing-attempt throttling, and does not prevent flash extraction. The tracker stores no bond;
  Android may retain a stale pairing record ("Forget device" if needed). Physically accessing reset
  opens the 300 s window. `espressif/ble_ota` default GAP name `nimble-ble-ota` is used; stock app
  compatibility depends on Android's system pairing + GATT retry and was not tested on a phone here.
- Meshtastic 2.8+ Strict signing would reject unsigned packets (out of scope; the receiver runs 2.7.26).
- Always-on 12 V charger idle draw is outside firmware scope and can dominate monthly energy use.
