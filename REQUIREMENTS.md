# Low-power Meshtastic GPS tracker firmware — Requirements

Status: approved for implementation (2026-12-27); board catalog extension approved 2026-12-29; implementation design in `DESIGN.md`
Target hardware: Heltec WiFi LoRa 32 V4 (ESP32-S3, SX1262 + FEM, 16 MB flash) with L76K GNSS by default; additional ESP32/ESP32-S3/C3/C6 GPS boards from the embedded Meshtastic catalog (`boards/meshtastic/`)
Purpose: reliable GPS position pings at very low power on a Meshtastic channel, received by a Meshtastic 2.7.26 node and usable with Home Assistant as a device tracker.

## 1. Scope

In scope: custom ESP-IDF firmware for the tracker that samples battery voltage, gets a GNSS fix, transmits Meshtastic-compatible encrypted position/telemetry packets, decides the next deep-sleep interval, and offers BLE OTA only after a cold boot; plus the embedded, generated board catalog and agent-driven sync tool that let the firmware build for other ESP GPS boards.

Out of scope:
- The 12 V → 5 V USB car charger / buck converter (always-on supply efficiency is not handled by this firmware).
- The receiving node, its Meshtastic configuration, MQTT and Home Assistant.
- Meshtastic/MeshCore firmware, mobile apps, or the Meshtastic phone/BLE API.
- LoRa receive, relaying, acknowledgements, direct messages, node database, display, buttons (other than reset), signing/AEAD.
- Hardware changes: the Heltec V4 battery divider, its GPIO and the existing connections stay as they are.
- Support for boards with PMU (AXP192/AXP2101), BQ27220 fuel gauge, IO expanders or `variant.cpp` hooks: those remain catalog-only until that hardware is implemented and reviewed.

## 2. Functional requirements

### FR-1 — One wake/sleep cycle
On every timer wake the firmware shall execute one bounded cycle and then enter deep sleep:
1. sample battery voltage and update the charging latch;
2. if not in low-battery protection, acquire a GNSS fix (within a bounded timeout);
3. transmit the position and battery telemetry on the private Meshtastic channel;
4. compute the next wake interval (FR-6);
5. enter deep sleep.

No other wakeups or background tasks are allowed. The only exception is the cold-boot BLE OTA window (FR-8).

### FR-2 — GNSS (L76K and board-described GNSS UART)
- Read NMEA from the selected board descriptor's GNSS UART (Heltec V4 default board: 9600 baud, GPS_RX 39 / GPS_TX 38; other boards use the descriptor's RX/TX and baud rate).
- Control the module with the descriptor's enable/standby/reset pins and polarities (Heltec V4: VGNSS enable GPIO34 active low, standby/wake GPIO40, reset GPIO42; PPS GPIO41 is not used). Pins absent on a board (`-1`) are skipped.
- Power strategy: keep the L76K in backup/standby between wakes so each wake gets a hot fix (~2 s instead of ~30 s cold), or power it fully down so the next wake is a cold start with the 90 s timeout. The strategy is configurable separately for the fast cycle (charging/moved/fast hold) and the slow cycle, so power-down can be used when the tracker is quiet while standby keeps hot fixes during activity.
- Fix timeout: 60 s (90 s after a cold start / first fix). Do not transmit invalid or zero coordinates; a fix is accepted only when the GNSS reports a valid fix.
- On a failed fix: skip the position packet, still send battery telemetry, and continue with the normal sleep decision.

### FR-3 — Position transmission
- Transmit the fix as a broadcast `POSITION_APP` (portnum 3) packet on the private channel, Meshtastic 2.7.26 on-air format (section 6).
- Include latitude/longitude (int32, 1e-7 degrees), altitude, fix time/timestamp (GPS time), location source = GNSS, and precision/satellite/HDOP fields where available.
- Broadcast destination `0xFFFFFFFF`, `want_ack = false`, `via_mqtt = false`.
- Hop limit and hop start shall be the configured normal value (same as the current tracker, default 3). Values of 0 must not be forced.
- Fire-and-forget: no acknowledgement or receive path.

### FR-4 — Telemetry and identity
- Every normal wake with a present battery and a valid measurement, transmit `TELEMETRY_APP` (portnum 67) `DeviceMetrics` with battery voltage (V), battery level (0–100 %) derived from the battery measurement (FR-5), and device uptime in seconds (`uptime_seconds`, the RTC uptime accumulator). Skip telemetry when battery sensing is `"none"`, the battery is absent or the measurement fails.
- Transmit `NODEINFO_APP` (portnum 4) on cold boot and at a configurable heartbeat (default 24 h), with the configured node number, long name, short name and the selected board descriptor's hardware model (Heltec V4 = `HELTEC_V4` 110).
- Use a stable Meshtastic node number and long name so the Home Assistant device-tracker entity can be updated.

### FR-5 — Battery measurement and charging detection
- Battery support is selected by one flavour string in `config/tracker_local.h`:
  `TRACKER_BATTERY_TYPE` = `"none"`, `"liion_usb"`, `"liion_solar"`, `"lead_acid_12v"` or
  `"agm_gel_12v"`. Each flavour bundles chemistry, ADC calibration, OCV curve, charging
  detection and low-battery policy; advanced overrides can replace individual values.
- Battery wiring precedence: (1) the selected board descriptor supplies sensing pins, ADC
  unit/channel, control pin/polarity/pull-up, attenuation and multiplier; (2) the flavour supplies
  chemistry/policy and, when the board provides a reviewed custom pack OCV, that OCV and absent
  floor replace the profile's chemistry defaults; (3) the explicit-wiring 12 V flooded/AGM-gel
  profiles keep their own external-divider wiring (GPIO6 / ADC1_CH5) regardless of board descriptor;
  (4) user advanced overrides apply last. A board descriptor without a battery ADC requires
  `TRACKER_BATTERY_TYPE "none"`; any battery flavour otherwise invalidates ordinary config with a
  specific board error.
- Measurement uses `esp_adc` oneshot with curve-fitting calibration, 15 averaged samples and the
  configured multiplier. Output is battery voltage (mV) and OCV percentage via full segment
  interpolation then one truncation (Meshtastic 2.7.26 behavior).
- `"none"`: no battery measurement, charging latch, low-battery protection or battery telemetry;
  normal timer deep sleep (USB 5 V adapter, power bank or bench). PC USB-host console debug hold
  remains separate.
- `"liion_usb"`: Heltec V4 on-board 1S Li-ion/LiPo on GPIO1 / ADC1_CH0, divider enable ADC_CTRL
  GPIO37 active high driven only while sampling, 2.5 dB attenuation, multiplier
  `4.9 * 1.045 = 5.1205`; 11-point OCV table (4190, 4050, 3990, 3890, 3800, 3720, 3630, 3530,
  3420, 3300, 3100 mV), linearly interpolated. Absent floor 2600 mV (Heltec with no battery reads
  ~2200 mV).
- `"liion_solar"`: same 1S Li-ion hardware and OCV table, for a panel on the Heltec V4 SH1.25-2P
  solar input (the board charger charges the JST Li-ion; the MCU sees only VBAT). Absent detection
  is disabled so deep discharge is treated as low battery and can recover. Solar panel voltage
  must match the V4 solar input (5 V-class; not a 12 V panel).
- `"lead_acid_12v"`: external divider on GPIO6 / ADC1_CH5, no control pin, 2.5 dB attenuation,
  multiplier 16.44 (calibrated); 11-point flooded/wet-cell OCV table (12650, 12570, 12490, 12410,
  12320, 12240, 12170, 12100, 12020, 11960, 11890 mV); charging enter > 13.0 V / exit < 12.8 V;
  absent floor 6000 mV.
- `"agm_gel_12v"`: same 12 V divider hardware; generic AGM/gel approximation 12850, 12750, 12650,
  12540, 12420, 12300, 12180, 12060, 11960, 11880, 11800 mV (anchored to marine AGM/gel charts:
  100 % ~12.85 V, 75 % ~12.6 V, 50 % ~12.3 V, 25 % ~12.0 V, 0 % ~11.8 V; manufacturer-specific
  curves vary and are overridden). Charging 13.0/12.8 V; absent floor 6000 mV.
- Charging detection is a voltage latch in RTC memory with hysteresis, used only while enabled:
  - 12 V flooded/AGM/gel profiles: enter > 13.0 V, exit < 12.8 V (works with charger/alternator);
  - 1S Li-ion profiles: disabled by default (0/0), because a Li-ion charger clamps at 4.2 V which
    is also a full cell's resting voltage; firmware/board expose no VBUS or charger-status signal
    on Heltec V4. Advanced override can set thresholds;
  - latch updates only from fresh voltage samples and is reset on non-deep-sleep resets. When
    disabled the latch is forced false.
- Absent battery (valid reading below the profile's absent floor): skip battery telemetry and
  low-battery protection, clear latch/count, and run normal timer cycles (no stay-awake loop).
  This handles USB-powered boards with no battery without false low-battery sleep; voltage alone
  cannot distinguish no battery from severe over-discharge.
- Advanced overrides (normally unset): ADC multiplier, GPIO/unit/channel/control/attenuation,
  control pull-up mode, custom OCV table/points, charging enter/exit, absent floor, recheck
  interval, confirm count/delay. Heltec V4 defaults remain exactly as specified above
  (`liion_usb`: GPIO37 control active high; 12 V profiles keep their explicit divider).

### FR-6 — Wake interval
After a normal cycle, the next deep-sleep interval is:
- 300 s if the charging latch is enabled and set, if the distance between this valid fix and
  the last transmitted position exceeds the movement threshold (default 100 m), or while the
  fast-mode hold is active;
- 900 s otherwise.
- The fast-mode hold keeps 300 s for 1800 s after the last cycle with charging set or movement
  detected; each such cycle refreshes it, and failed fixes or sub-threshold movement samples do
  not clear it.
- Charging-based fast interval is active for the 12 V flooded/AGM/gel profiles by default; for
  1S Li-ion profiles charging detection is off by default, so only movement triggers fast mode.
- The movement reference is updated on every valid transmitted position.
- With no valid fix, the charging state and any active fast-mode hold decide the interval.

### FR-7 — Low-battery protection (recoverable sleep by default)
- Low-battery cutoff is profile-driven by `TRACKER_BATTERY_LOW_BATT_PCT` (0–95 %): default 0 %
  for Li-ion (3100 mV) and 10 % for flooded lead-acid (11960 mV) and AGM/gel (11880 mV), derived
  from the active OCV table (including custom tables) with a recovery threshold 5 percentage
  points higher for Li-ion (3200 mV) and 10 points higher for 12 V profiles (flooded 12020 mV,
  AGM/gel 11960 mV). Configuration rejects
  out-of-range percentages, zero recheck interval and recovery at or above charging exit when
  charging detection is enabled.
- Debounce against transient sags (e.g. engine cranking): at the first low reading skip GNSS and
  transmissions and re-sample after 60 s; repeat up to 3 times (initial sample + three re-checks,
  ~3 min). Any sample at or above cutoff during this confirmation cancels and returns to normal.
- On confirmed low:
  - default (`TRACKER_BATTERY_HARD_OFF 0`): enter recoverable hibernation: deep sleep with GNSS
    powered down (VGNSS high), SX1262 sleep, FEM disabled and BLE off, waking every
    `TRACKER_BATTERY_RECHECK_S` (default 3600 s) only to sample the battery. While below recovery,
    stay hibernating without GNSS/TX/telemetry; at or above recovery, clear the state and run a
    normal cycle (cold GNSS timeout). A failed measurement while confirming or hibernating keeps
    the state and never resumes GNSS/TX on unknown voltage.
  - `TRACKER_BATTERY_HARD_OFF 1`: permanent deep sleep with no wakeup source, until hardware
    reset or power cycle (the previous behavior). This is deep sleep, not removal of the 5 V rail.
- Battery-absent handling or a connected PC USB host (debug mode) overrides low-battery state:
  absent clears the state and continues normal timed cycles; PC host debug clears the state,
  ignores low-battery protection and holds the console awake.
- Reset while the battery is still low repeats the debounce and returns to the low-power path.
- Confirmed-low and hibernating paths never open the BLE OTA window (`normal_cycle` false).
- Complete power-off is not possible on the Heltec V4 in this setup (the always-on 5 V supply has
  no software-controlled main rail); deep sleep is the lowest-power state available.

### FR-8 — Cold-boot BLE OTA window
- A cold boot is only a power-on reset or an external reset-pin reset: `esp_reset_reason()` is `ESP_RST_POWERON` or `ESP_RST_EXT`.
- Timer wake, OTA software restart, watchdog, panic and brownout resets must not enable BLE.
- On a cold boot, enable BLE for a 300 s base window. While at least one BLE connection remains active, extend the window by up to 600 s (900 s total hard cap with the default window). Disconnecting after the base window ends the window immediately; reaching the hard cap stops BLE even if still connected.
- During the window the device stays awake and runs the Espressif BLE OTA profile (compatible with the official ESP BLE OTA Android/iOS app), advertising a recognizable device name.
- BLE OTA requires an authenticated, encrypted pairing using a compiled-in 6-digit passkey (`TRACKER_OTA_PASSKEY`, 100000–999999) entered in the phone's system pairing dialog. The tracker stores no bonds or keys in NVS; every connection requires pairing. The passkey is never logged.
- A missing or invalid OTA passkey disables only BLE OTA (no BLE init or advertising, with a non-secret error log); normal tracking continues when the rest of the configuration is valid. If both the tracker configuration and the OTA passkey are invalid, the device neither transmits nor offers BLE OTA and requires USB recovery.
- The initial normal position/telemetry cycle runs once at window entry; the window does not otherwise change the TX schedule.
- A pending OTA image verified after an OTA restart still runs the normal cycle and confirms or rolls back the image (FR-9), without opening the BLE window.
- Once the window expires or the connected extension ends, stop NimBLE and the BT controller explicitly, disable BLE and enter deep sleep with the normal interval.
- If an OTA session starts, stay awake while it makes progress. All OTA waits are bounded: 60 s without received data (configurable progress timeout) fails the session with `esp_ota_abort()` and clears writer state. Within the remaining window advertising may resume; after window expiry stop BLE and enter deep sleep.
- The device is otherwise unreachable while asleep, so opening the window requires pressing the reset button. Timer wakes must never enable BLE.

### FR-9 — OTA safety
- Use the two OTA app partitions and bootloader rollback (`esp_ota`); the OTA image is our own application `.bin`.
- A new image must mark itself valid (`esp_ota_mark_app_valid_cancel_rollback()`) after passing boot self-check: completing one normal wake cycle (battery sample, GNSS attempt, TX attempt); a failed or unconfirmed image rolls back to the previous firmware.
- Tracker configuration is compiled into the app image from files under `config/`; an OTA update installs the new image with its own compiled-in configuration. The firmware must never erase or repurpose the NVS partition.
- OTA component: `espressif/ble_ota` 0.1.18 vendored in `components/ble_ota` with local authenticated-pairing patches (`components/ble_ota/PATCHES.md`); fallback `espressif/esp_ota_service` if needed; no custom phone app.

### FR-10 — Configuration
- All tracker settings live in files under `config/` in the project and are compiled into the firmware image (no menuconfig, no NVS-stored tracker configuration): channel name and PSK, LoRa region label and modem settings/frequency, hop limit, TX power, node number, long/short name, wake intervals, movement threshold, battery flavour (`TRACKER_BATTERY_TYPE`: none/Li-ion USB/Li-ion solar/lead-acid/AGM-gel) with optional low-battery percentage and hard-off toggle plus advanced overrides, OTA window, progress timeout and OTA passkey, GNSS timeout and GNSS power strategies for the fast and slow cycles. Board selection is build-time via PlatformIO environment / `TRACKER_BOARD_INDEX` (default 0 = Heltec V4), not a config macro.
- Defaults: those in section 5. `config/tracker_local.h` (gitignored; copied from `config/tracker_local.example.h`) holds all settings including channel name and PSK (hex or Meshtastic base64); it is compiled into the firmware and never logged or committed.
- Reconfiguring: edit the config file(s), rebuild, and flash or OTA the new image. No NVS erase or reset sequence is required.
- The `nvs` partition (0x9000, 0x5000) remains reserved for ESP-IDF/BLE internal data; it is not used for tracker settings.
- If no valid ordinary configuration exists (missing/invalid channel, PSK or node identity, or failed validation) but the OTA passkey is valid, the node shall not transmit; the authenticated BLE OTA window is still active on a cold boot.
- The OTA passkey is validated separately from ordinary configuration. If the OTA passkey is invalid, BLE OTA is not started; if ordinary configuration is also invalid, the node neither transmits nor offers OTA (USB recovery). A valid ordinary configuration with an invalid OTA passkey still runs normally without BLE OTA.

### FR-11 — Board catalog and upstream sync
- Borrow Meshtastic upstream ESP GPS board descriptions as a fully embedded, checked-in generated catalog under `boards/meshtastic/` with generated board JSONs `boards/mst_<id>.json`. No upstream fetch or git submodule at build time.
- Only ESP boards with GPS capability are imported. Extract board definitions from a pinned upstream tag/commit using a local checkout and its resolved PlatformIO config; generation must be deterministic and fail closed on unresolved pins/symbols (no guessed values).
- Canonicalize display-only/tft-only env aliases into one board; hardware fields of merged envs must match or generation fails. Keep Heltec V4 at board index 0 and preserve its existing pin/power behavior (VEXT unmanaged).
- Mark explicit support tiers in the generated manifest: `catalog-only` (blocked, no descriptor), then `unverified`, `compile-tested`, `bench-tested`, `low-power-verified`, `ota-verified` for generated descriptors. Only boards for which hardware verification was actually performed may advance beyond `compile-tested`.
- Blocks for unsupported hardware: PMU (AXP192/AXP2101), BQ27220 gauge, IO expanders and non-trivial `variant.cpp` hooks remain catalog-only with recorded blockers.
- Embedded periodic-agent brief (`tools/meshtastic_sync/AGENT_BRIEF.md`) describes how to sync, review, test and report against a new upstream checkout. `--check` must verify the on-disk catalog matches deterministic regeneration.
- Generated descriptor coverage: radios SX1262/SX1268/LLCC68/RF95, FEM none/GC1109/KCT8103L/both, GNSS enable/reset/standby pins and polarities, rails (VEXT, power enables, antenna switch, LORA_EN), and battery ADC wiring. Boards whose radio/FEM/GNSS/battery cannot be represented are blocked rather than approximated.

## 3. Non-functional requirements

### NFR-1 — Energy
- Deep sleep, BLE off, radio off, GNSS in its chosen low-power state: board current target ≤ 50 µA at the 5 V input (Heltec spec < 20 µA; GNSS backup current measured separately).
- Routine wake energy target ≤ 0.1 mAh per wake (hot fix + position + telemetry TX).
- Average current at the board supply input, excluding the always-on 12 V USB charger and the 7.8 µA divider (both out of scope): ≤ 0.5 mA in default 900 s mode and ≤ 1.5 mA in 300 s fast mode, measured over at least 24 h.
- No wakeups other than the scheduled timer and cold boot; GNSS is active only during the fix attempt; BLE only during the cold-boot window; no LoRa receive.

### NFR-2 — Latency and availability
- A routine wake completes and returns to sleep within ≤ 15 s with a hot fix, and ≤ 60 s worst case (timeout, cold start up to 90 s).
- Maximum position age: 15 min in default mode, 5 min in charging/moving mode (plus fix and TX time).
- A failed fix must not block the next wake; the next wake retries.

### NFR-3 — Reliability and robustness
- All waits are bounded: UART/NMEA, SX1262 BUSY, BLE, fix timeout. A watchdog is enabled.
- Every timer wake must reach deep sleep, including on GNSS, radio or ADC failure.
- No transmission with invalid coordinates; no transmission while in low-battery protection.
- RTC-retained state (charging latch, fast-mode hold deadline, last position, counters) is validated on every boot (cold boot, reset and deep-sleep wake).
- OTA failure cannot leave the tracker without a bootable image (rollback, FR-9).

### NFR-4 — Compatibility
- On-air compatibility with Meshtastic 2.7.26 receivers: packet header, channel hash, AES-CTR channel encryption, nonce layout and protobufs as in section 6. No changes to the receiving node, MQTT or Home Assistant.
- Private channel encryption follows the current channel PSK (16- or 32-byte AES-CTR key or 1-byte default alias); no AEAD/signing (not present in 2.7.26).
- OTA compatible with the official ESP BLE OTA Android app; same GATT profile for iOS if available.
- Implemented as a standalone ESP-IDF application (NimBLE, RadioLib or direct SX1262 driver, mbedTLS); no Meshtastic/MeshCore codebase.

### NFR-5 — Security and privacy
- Only the private-channel PSK protects positions; the PSK lives in the gitignored `config/tracker_local.h`, is compiled into the app image, and never appears in logs or the repo.
- BLE is enabled only during the cold-boot window (300 s base, up to 600 s extra while connected, 900 s hard cap with the default). OTA requires authenticated, encrypted pairing with a reusable 6-digit static passkey compiled into the firmware (`TRACKER_OTA_PASSKEY`, never logged); no bonds or keys are stored in NVS. Physical reset access still gates availability of the window. The PIN does not provide firmware-signature verification, pairing-attempt throttling, or protection against flash extraction.
- No public MQTT or other network exposure from the tracker.

### NFR-6 — Maintainability and testability
- Single small codebase with clear modules: config, board catalog, battery, GNSS, LoRa/Meshtastic encoder, scheduler, OTA, power management.
- The Meshtastic packet encoder/encryption is host-testable against known vectors and verified on air with a Meshtastic 2.7.26 receiver.
- Board catalog invariants, board selection/config precedence and the sync extraction tool's fail-closed/canonicalization behavior are covered by host tests.
- All tunables from FR-10 are in one configuration structure, defaults in one place.
- Release builds carry a semver app version.

## 4. Hardware interface and fixed values

Heltec V4 default (board index 0) from the Meshtastic `heltec_v4` variant and `diy/heltec_v4_12v/variant.h` (unchanged). Other supported boards use the generated descriptor in `boards/meshtastic/boards_generated.h` / `manifest.json` (provenance recorded there; hardware unverified unless marked otherwise):

| Function | Value |
|---|---|
| Battery ADC | Li-ion profiles: GPIO1 / ADC1_CH0, ADC_CTRL enable GPIO37 active high, attenuation 2.5 dB, multiplier 5.1205, filtered. 12 V profiles: GPIO6 / ADC1_CH5, no control pin, multiplier 16.44 |
| Battery chemistry | Flavours: Li-ion/LiPo OCV 4190..3100 mV; flooded lead-acid 12650..11890 mV; generic AGM/gel 12850..11800 mV (FR-5). Heltec V4 solar input SH1.25-2P charges the JST 1S Li-ion only (board hardware) |
| Battery divider | Default on-board lithium divider. 12 V override: 1 MΩ + 510 kΩ over 100 kΩ (nominal 16.1:1), 100 nF, clamp diodes; always connected, ~7.8 µA at 12.6 V |
| Supply | Always-on 12 V cigarette-socket USB charger → Heltec 5 V (out of scope for power optimisation) |
| SX1262 | CS 8, SCK 9, MOSI 10, MISO 11, RST 12, BUSY 13, DIO1 14; DIO2 as RF switch; DIO3 TCXO 1.8 V |
| RF FEM | VFEM power GPIO7; CSD GPIO2; GC1109 PA mode GPIO46 (V4.2) or KCT8103L CTX GPIO5 (V4.3); DIO2 selects TX/RX path |
| GNSS (L76K, expansion kit) | VGNSS enable GPIO34 (active low), standby GPIO40, reset GPIO42, ESP RX 39, ESP TX 38, PPS 41 unused; 9600 baud |
| Other pins | VEXT GPIO36 (active low; OLED / antenna boost), LED_POWER GPIO35, button GPIO0, ADC_CTRL GPIO37 (on-board LiPo divider enable, active high; controlled by battery config) |
| Flash / partitions | 16 MB: app0/ota_0 0x10000, app1/ota_1 0x650000, nvs 0x9000, otadata 0xe000 (`default_16MB.csv`) |

The OLED is not used in normal operation. The RF FEM power and mode pins must be driven exactly as the variant specifies for transmit.

## 5. Defaults

| Parameter | Default |
|---|---|
| Board | Heltec WiFi LoRa 32 V4 (`TRACKER_BOARD_INDEX` 0 / `pio run -e heltec_v4`); generated envs in `boards/meshtastic/envs.ini` |
| Default wake interval | 900 s |
| Fast wake interval | 300 s |
| Fast-mode hold | 1800 s after the last charging/movement sample |
| Movement threshold | 100 m |
| Battery flavour | `TRACKER_BATTERY_TYPE "liion_usb"` (template default); choices `"none"`, `"liion_usb"`, `"liion_solar"`, `"lead_acid_12v"`, `"agm_gel_12v"` |
| Battery sensing | Li-ion: GPIO1 / ADC1_CH0, ADC_CTRL GPIO37 active high, 2.5 dB atten, multiplier 5.1205, 11-point Li-ion OCV 4190..3100 mV. 12 V: GPIO6 / ADC1_CH5, 2.5 dB atten, multiplier 16.44, flooded 12650..11890 mV or AGM/gel 12850..11800 mV |
| Battery none | `"none"`: no measurement, telemetry, charging latch or low-battery protection; normal timer deep sleep |
| Charging enter / exit | 12 V flooded/AGM/gel profiles > 13.0 V / < 12.8 V; 1S Li-ion profiles disabled (0/0) |
| Low-battery cutoff | Li-ion 0 % = 3100 mV (recovery 3200 mV); flooded 10 % = 11960 mV (recovery 12020 mV); AGM/gel 10 % = 11880 mV (recovery 11960 mV); overridable via `TRACKER_BATTERY_LOW_BATT_PCT` 0–95 |
| Low-battery confirmation | `confirm_count` 3, `confirm_delay_s` 60; any sample >= cutoff cancels |
| Low-battery result | Recoverable deep sleep with hourly battery recheck (`TRACKER_BATTERY_RECHECK_S` 3600), resume at recovery threshold; `TRACKER_BATTERY_HARD_OFF 1` selects permanent no-wakeup sleep until reset/power cycle |
| BLE OTA window | 300 s, cold boot only (`ESP_RST_POWERON` / `ESP_RST_EXT`) |
| OTA progress timeout | 60 s without data; session aborts (`esp_ota_abort`) |
| GNSS fix timeout | 60 s (90 s cold) |
| UART baud | 9600 |
| Hop limit | configurable, same as current tracker (default 3) |
| NodeInfo heartbeat | cold boot + every 24 h |
| Telemetry | DeviceMetrics every wake |
| LoRa parameters | must match the receiving node (region, preset, frequency, bandwidth, spreading factor, coding rate, sync word, preamble) |
| Channel | name + PSK of the existing private channel |
| Node identity | configured node number, long name, short name; hw_model from selected board descriptor (Heltec V4 `HELTEC_V4` = 110) |
| Config source | `config/tracker_local.h` (gitignored, compiled in; template `config/tracker_local.example.h`); reconfigure by editing, rebuilding and flashing/OTA |
| NVS partition | kept for ESP-IDF/BLE internal data only; never erased by firmware; no tracker settings stored there |

## 6. Meshtastic 2.7.26 on-air contract

Broadcast packet on the private channel, all multi-byte fields little-endian:

- 16-byte header: `to` (u32 = 0xFFFFFFFF), `from` (u32 node number), `id` (u32, non-zero, incrementing per packet), `flags` (u8: bits 0–2 hop_limit, bit 3 want_ack = 0, bit 4 via_mqtt = 0, bits 5–7 hop_start), `channel` (u8 hash), `next_hop` (u8 = 0), `relay_node` (u8 = last byte of the originating node number, `node_number & 0xFF`).
- Packet IDs: on every non-deep-sleep reset (power-on, external/software/watchdog/brownout reset) seed a nonzero random base with `esp_random()`; retain the counter in RTC memory across deep sleep and increment per packet, skipping 0 on wrap. This matches Meshtastic 2.7.26's reset-avoidance and prevents `(from, id)` duplicate suppression and AES-CTR nonce reuse after resets/OTA.
- Payload: AES-CTR encrypted serialized `Data` message `{ portnum, payload }`.
- Key: channel PSK. 16 bytes = AES-128, 32 bytes = AES-256; 1-byte alias expands to the Meshtastic default key with last byte += alias − 1; 0 or empty = no encryption.
- Channel hash: XOR of all channel name bytes XOR XOR of all key bytes.
- Nonce (16 bytes): bytes 0–3 packet id (LE u32), 4–7 zero, 8–11 `from` node (LE u32), 12–15 block counter (0, 1, …; 4-byte counter).
- Portnums: POSITION_APP = 3, NODEINFO_APP = 4, TELEMETRY_APP = 67.
- Protobuf schemas: Meshtastic 2.7.26 `Data`, `Position`, `Telemetry`/`DeviceMetrics`, `NodeInfo`/`User`.
- No 2.8 features (no PKI, no signing, no AEAD) are required or used.

## 7. Verification

- Bench: deep-sleep and average current measurement over ≥ 24 h; GNSS hot/cold fix timing and both power strategies; charging latch checked with a bench supply (13.0 V / 12.8 V thresholds); GPIO hold keeps the L76K in the chosen state across deep sleep.
- Reset matrix: power-on and reset-pin boot advertise BLE for 300 s; timer wake, `esp_restart()`, task watchdog and brownout do not enable BLE; a pending OTA image confirms after the first successful normal cycle or rolls back.
- Battery profiles: each flavour selects the documented pins/ADC/OCV/policy; custom override order (profile → overrides → OCV validation → threshold derivation) covered by host tests; AGM/gel curve points and derived 10 %/20 % thresholds tested; Li-ion 0 %/5 % thresholds tested.
- Low-battery: below cutoff the initial sample plus three 60 s re-checks skip GNSS/TX; transient recovery cancels confirmation; persistent low enters hibernating deep sleep (GNSS/FEM/radio/BLE off, no TX) with hourly voltage-only rechecks; recovery at/above the +5 % threshold resumes a normal cycle using the cold GNSS timeout; failed measurement during confirm/hibernate never resumes TX; `HARD_OFF=1` has no timer wake; absent battery and PC USB host override paths behave as specified; hardware reset with voltage restored resumes operation.
- Absent/USB: a Heltec V4 with no JST battery on 5 V USB reads ~2200 mV and is treated as absent (Li-ion USB floor 2600 mV): no telemetry/protection, normal timer cycles; 12 V divider with no battery reads 0 V and is absent below 6000 mV; PC USB host debug holds the console awake and ignores low-battery protection; a dumb 5 V supply/power bank does not trigger debug hold.
- On air: a Meshtastic 2.7.26 receiver gets position and telemetry from the tracker on the private channel; Home Assistant device tracker and battery sensors update; captured frame compared with the 2.7.26 spec including `relay_node = node & 0xFF`, and packet IDs differ across reset cycles.
- OTA: official ESP BLE OTA Android app prompts for the 6-digit PIN via Android's system pairing dialog and flashes a new `.bin` inside the cold-boot window; wrong/cancelled PIN and unauthenticated characteristic/CCCD access are rejected; reconnect prompts again; no PIN appears in logs; disconnect mid-transfer aborts within the progress timeout, keeps the previous image bootable, stops BLE and reaches deep sleep; failed image rolls back; the new image runs with its compiled-in configuration and NVS is untouched; timer wake confirms BLE stays off.
- No valid configuration: with a valid OTA passkey the node never transmits but a cold boot still offers authenticated BLE OTA; with an invalid OTA passkey BLE is not initialized (normal tracking still runs if ordinary config is valid; otherwise USB recovery is required); a timer wake reaches deep sleep.
- Soak: several days on battery, verifying cadence (900 s default, 300 s while charging or moving, and the 1800 s fast hold after activity) and no unexpected wakeups.
- Board catalog: `sync_boards.py --check` reports the catalog up to date and deterministic; host tests cover canonical `heltec_v4` parity (including VEXT unmanaged), catalog invariants (soc/flash/radio/FEM/GNSS/battery), board selection by `TRACKER_BOARD_INDEX`, battery precedence (board wiring, custom OCV, explicit 12 V wiring, user overrides), no-ADC board rejection, and the sync tool's synthetic fail-closed/canonicalization fixtures. Build a representative sample of generated envs (4 MB and 16 MB, Xtensa and RISC-V, radio variants, FEM and non-FEM) and record only actually built envs as `compile-tested`; all other board hardware remains unverified.
