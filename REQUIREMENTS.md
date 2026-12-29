# Low-power Meshtastic GPS tracker firmware — Requirements

Status: approved for implementation (2026-12-27); implementation design in `DESIGN.md`
Target hardware: Heltec WiFi LoRa 32 V4 (ESP32-S3, SX1262 + FEM, 16 MB flash) with L76K GNSS
Purpose: reliable GPS position pings at very low power on a Meshtastic channel, received by a Meshtastic 2.7.26 node and usable with Home Assistant as a device tracker.

## 1. Scope

In scope: custom ESP-IDF firmware for the tracker that samples battery voltage, gets a GNSS fix, transmits Meshtastic-compatible encrypted position/telemetry packets, decides the next deep-sleep interval, and offers BLE OTA only after a cold boot.

Out of scope:
- The 12 V → 5 V USB car charger / buck converter (always-on supply efficiency is not handled by this firmware).
- The receiving node, its Meshtastic configuration, MQTT and Home Assistant.
- Meshtastic/MeshCore firmware, mobile apps, or the Meshtastic phone/BLE API.
- LoRa receive, relaying, acknowledgements, direct messages, node database, display, buttons (other than reset), signing/AEAD.
- Hardware changes: the battery divider, its GPIO and the existing connections stay as they are.

## 2. Functional requirements

### FR-1 — One wake/sleep cycle
On every timer wake the firmware shall execute one bounded cycle and then enter deep sleep:
1. sample battery voltage and update the charging latch;
2. if not in low-battery protection, acquire a GNSS fix (within a bounded timeout);
3. transmit the position and battery telemetry on the private Meshtastic channel;
4. compute the next wake interval (FR-6);
5. enter deep sleep.

No other wakeups or background tasks are allowed. The only exception is the cold-boot BLE OTA window (FR-8).

### FR-2 — GNSS (L76K)
- Read NMEA from the L76K over UART at 9600 baud (GPS_RX 39 / GPS_TX 38).
- Control the module with the existing pins: VGNSS enable GPIO34 (active low), standby/wake GPIO40, reset GPIO42. PPS GPIO41 is not used.
- Default power strategy: keep the L76K in backup/standby between wakes so each wake gets a hot fix (~2 s instead of ~30 s cold). The strategy must be switchable to full power-down if measurements show that backup current exceeds the budget.
- Fix timeout: 60 s (90 s after a cold start / first fix). Do not transmit invalid or zero coordinates; a fix is accepted only when the GNSS reports a valid fix.
- On a failed fix: skip the position packet, still send battery telemetry, and continue with the normal sleep decision.

### FR-3 — Position transmission
- Transmit the fix as a broadcast `POSITION_APP` (portnum 3) packet on the private channel, Meshtastic 2.7.26 on-air format (section 6).
- Include latitude/longitude (int32, 1e-7 degrees), altitude, fix time/timestamp (GPS time), location source = GNSS, and precision/satellite/HDOP fields where available.
- Broadcast destination `0xFFFFFFFF`, `want_ack = false`, `via_mqtt = false`.
- Hop limit and hop start shall be the configured normal value (same as the current tracker, default 3). Values of 0 must not be forced.
- Fire-and-forget: no acknowledgement or receive path.

### FR-4 — Telemetry and identity
- Every wake, transmit `TELEMETRY_APP` (portnum 67) `DeviceMetrics` with battery voltage (V) and battery level (0–100 %), derived from the battery measurement (FR-5).
- Transmit `NODEINFO_APP` (portnum 4) on cold boot and at a configurable heartbeat (default 24 h), with the configured node number, long name, short name and hardware model (HELTEC_V4 = 110).
- Use a stable Meshtastic node number and long name so the Home Assistant device-tracker entity can be updated.

### FR-5 — Battery measurement and charging detection
- Battery sensing is configured in `config/tracker_local.h` with `TRACKER_BATTERY_*` macros; all
  pins, ADC settings and voltage levels are part of the main config file. Default matches
  Meshtastic's Heltec V4 lithium battery setup:
  - on-board lithium battery on GPIO1 / ADC1_CH0, divider enable ADC_CTRL GPIO37 (active high,
    driven only while sampling), ADC attenuation 2.5 dB, multiplier `4.9 * 1.045 = 5.1205`,
    curve-fit calibration, 15 averaged samples.
  - 11-point Li-ion/LiPo OCV table (4190, 4050, 3990, 3890, 3800, 3720, 3630, 3530, 3420, 3300,
    3100 mV), linearly interpolated; >= 4190 mV reports 100 %, <= 3100 mV reports 0 %.
- Set `TRACKER_BATTERY_ENABLE` to 0 when no battery is present: battery measurement, charging
  latch, low-battery protection and battery telemetry are skipped; the wake interval then depends
  only on movement.
- 12 V lead-acid divider override (kept in the commented block in `config/tracker_local.example.h`
  and in `docs/hardware/12v-sense.md`): GPIO6 / ADC1_CH5, no control pin, attenuation 2.5 dB,
  multiplier 16.44, 11-point OCV table (12650..11890 mV), charging enter > 13.2 V / exit < 13.0 V,
  low-battery cutoff 11.89 V.
- Charging detection is latched in RTC memory across deep sleep; thresholds are configurable:
  - default Li-ion/LiPo: enter charging state when battery voltage > 4.2 V, leave below 4.1 V;
  - 12 V override: enter > 13.2 V, leave < 13.0 V;
  - the latch is only changed by fresh voltage samples, with hysteresis as above.

### FR-6 — Wake interval
After the cycle, the next deep-sleep interval is:
- 300 s if the charging latch is set, or if the distance between this valid fix and the last transmitted position exceeds the movement threshold (default 100 m);
- 900 s otherwise.
- The movement reference is updated on every valid transmitted position.
- With no valid fix, only the charging state decides the interval.

### FR-7 — Low-battery protection (permanent sleep at 0 %)
- 0 % is the last point of the configured OCV table: low-battery cutoff defaults to 3100 mV
  (Li-ion/LiPo) and is 11890 mV with the 12 V lead-acid override (`TRACKER_BATTERY_LOW_BATT_MV`).
- Debounce against transient sags (e.g. engine cranking): at the first low reading skip GNSS and transmissions and re-sample after 60 s; repeat up to 3 times (initial sample + three re-checks, ~3 min).
- Any sample at or above `low_batt_mv` cancels the confirmation and returns to normal operation.
- If all confirmation samples stay below `low_batt_mv`, enter permanent deep sleep: `esp_deep_sleep_start()` with no timer wakeup enabled. GNSS is powered down (VGNSS high), the SX1262 is put to sleep, the FEM is disabled and BLE is off.
- Permanent sleep has no timed re-check and no resume threshold; only a hardware reset or power cycle wakes the device. If reset while the battery is still low, the debounce runs again and the device returns to permanent sleep.
- Configurable parameters and defaults: `low_batt_mv = 3100` (12 V override 11890), `confirm_count = 3`, `confirm_delay_s = 60`. When `TRACKER_BATTERY_ENABLE` is 0, low-battery protection is disabled.
- Complete power-off is not possible on the Heltec V4 in this setup (the always-on 5 V supply has no software-controlled main rail); permanent deep sleep is the lowest-power state available.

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
- All tracker settings live in files under `config/` in the project and are compiled into the firmware image (no menuconfig, no NVS-stored tracker configuration): channel name and PSK, LoRa region label and modem settings/frequency, hop limit, TX power, node number, long/short name, wake intervals, movement threshold, battery enable/GPIO/ADC channel/attenuation/multiplier/OCV table, charging thresholds, low-battery thresholds/confirmation, OTA window, progress timeout and OTA passkey, GNSS timeout and GNSS power strategy.
- Defaults: those in section 5. `config/tracker_local.h` (gitignored; copied from `config/tracker_local.example.h`) holds all settings including channel name and PSK (hex or Meshtastic base64); it is compiled into the firmware and never logged or committed.
- Reconfiguring: edit the config file(s), rebuild, and flash or OTA the new image. No NVS erase or reset sequence is required.
- The `nvs` partition (0x9000, 0x5000) remains reserved for ESP-IDF/BLE internal data; it is not used for tracker settings.
- If no valid ordinary configuration exists (missing/invalid channel, PSK or node identity, or failed validation) but the OTA passkey is valid, the node shall not transmit; the authenticated BLE OTA window is still active on a cold boot.
- The OTA passkey is validated separately from ordinary configuration. If the OTA passkey is invalid, BLE OTA is not started; if ordinary configuration is also invalid, the node neither transmits nor offers OTA (USB recovery). A valid ordinary configuration with an invalid OTA passkey still runs normally without BLE OTA.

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
- RTC-retained state (charging latch, last position, counters) is validated on every boot (cold boot, reset and deep-sleep wake).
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
- Single small codebase with clear modules: config, battery, GNSS, LoRa/Meshtastic encoder, scheduler, OTA, power management.
- The Meshtastic packet encoder/encryption is host-testable against known vectors and verified on air with a Meshtastic 2.7.26 receiver.
- All tunables from FR-10 are in one configuration structure, defaults in one place.
- Release builds carry a semver app version.

## 4. Hardware interface and fixed values

From the Meshtastic `heltec_v4` variant and `diy/heltec_v4_12v/variant.h` (unchanged):

| Function | Value |
|---|---|
| Battery ADC | Default Li-ion: GPIO1 / ADC1_CH0, ADC_CTRL enable GPIO37 active high, attenuation 2.5 dB, multiplier 5.1205, filtered. 12 V override: GPIO6 / ADC1_CH5, no control pin, multiplier 16.44 |
| Battery chemistry | Default Li-ion/LiPo OCV 4190..3100 mV; 12 V override 55 Ah lead-acid OCV 12650..11890 mV (both as in FR-5) |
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
| Default wake interval | 900 s |
| Fast wake interval | 300 s |
| Movement threshold | 100 m |
| Battery sensing | Enabled by default: GPIO1 / ADC1_CH0, ADC_CTRL GPIO37 active high, 2.5 dB atten, multiplier 5.1205, 11-point Li-ion OCV 4190..3100 mV |
| Battery disabled | `TRACKER_BATTERY_ENABLE 0`: no measurement, telemetry, charging latch or low-battery protection |
| Charging enter / exit | Default > 4.2 V / < 4.1 V (12 V override: > 13.2 V / < 13.0 V) |
| Low-battery cutoff | Default < 3100 mV (OCV 0 %); 12 V override < 11890 mV (11.89 V) |
| Low-battery confirmation | `confirm_count` 3, `confirm_delay_s` 60; any sample >= cutoff cancels |
| Low-battery result | permanent deep sleep, no timer wakeup; reset or power cycle only |
| BLE OTA window | 300 s, cold boot only (`ESP_RST_POWERON` / `ESP_RST_EXT`) |
| OTA progress timeout | 60 s without data; session aborts (`esp_ota_abort`) |
| GNSS fix timeout | 60 s (90 s cold) |
| UART baud | 9600 |
| Hop limit | configurable, same as current tracker (default 3) |
| NodeInfo heartbeat | cold boot + every 24 h |
| Telemetry | DeviceMetrics every wake |
| LoRa parameters | must match the receiving node (region, preset, frequency, bandwidth, spreading factor, coding rate, sync word, preamble) |
| Channel | name + PSK of the existing private channel |
| Node identity | configured node number, long name, short name; hw_model HELTEC_V4 = 110 |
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

- Bench: deep-sleep and average current measurement over ≥ 24 h; GNSS hot/cold fix timing and both power strategies; charging latch checked with a bench supply (13.2 V / 13.0 V thresholds); GPIO hold keeps the L76K in the chosen state across deep sleep.
- Reset matrix: power-on and reset-pin boot advertise BLE for 300 s; timer wake, `esp_restart()`, task watchdog and brownout do not enable BLE; a pending OTA image confirms after the first successful normal cycle or rolls back.
- Low-battery: below 11.89 V the initial sample plus three 60 s re-checks skip GNSS/TX; a transient recovery cancels confirmation; persistent low enters permanent deep sleep with no timer wake, GNSS/FEM/radio/BLE off; hardware reset with voltage restored resumes operation.
- On air: a Meshtastic 2.7.26 receiver gets position and telemetry from the tracker on the private channel; Home Assistant device tracker and battery sensors update; captured frame compared with the 2.7.26 spec including `relay_node = node & 0xFF`, and packet IDs differ across reset cycles.
- OTA: official ESP BLE OTA Android app prompts for the 6-digit PIN via Android's system pairing dialog and flashes a new `.bin` inside the cold-boot window; wrong/cancelled PIN and unauthenticated characteristic/CCCD access are rejected; reconnect prompts again; no PIN appears in logs; disconnect mid-transfer aborts within the progress timeout, keeps the previous image bootable, stops BLE and reaches deep sleep; failed image rolls back; the new image runs with its compiled-in configuration and NVS is untouched; timer wake confirms BLE stays off.
- No valid configuration: with a valid OTA passkey the node never transmits but a cold boot still offers authenticated BLE OTA; with an invalid OTA passkey BLE is not initialized (normal tracking still runs if ordinary config is valid; otherwise USB recovery is required); a timer wake reaches deep sleep.
- Soak: several days on battery, verifying cadence (900 s default, 300 s while charging or moving) and no unexpected wakeups.
