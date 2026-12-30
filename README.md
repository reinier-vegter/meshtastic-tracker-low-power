# Low-power Meshtastic GPS tracker firmware

Standalone ESP-IDF firmware, defaulting to the Heltec V4 (ESP32-S3 + SX1262 + FEM + L76K GNSS), with
a generated board catalog for other ESP32/ESP32-S3/C3/C6 GPS boards borrowed from Meshtastic 2.7.26:
one wake/sleep cycle, GNSS fix, and Meshtastic 2.7.26-compatible encrypted uplink packets
(Position, Telemetry, NodeInfo) on a Meshtastic channel. It is TX-only: no Meshtastic phone API,
no channel receive/relay, no display.

Specification: [`REQUIREMENTS.md`](REQUIREMENTS.md). Design and verification gaps: [`DESIGN.md`](DESIGN.md).

## Hardware assumptions (default `heltec_v4`)

- Heltec WiFi LoRa 32 V4 (16 MB flash), powered from a 5 V supply.
- Battery support is chosen with one line in `config/tracker_local.h` (default `"liion_usb"`).
  See [Battery, charging and sleep](#battery-charging-and-sleep) for the options and behaviour.
- GNSS L76K UART1 9600: ESP TX GPIO38, ESP RX GPIO39; VGNSS GPIO34 (active low), standby/wake GPIO40,
  reset GPIO42; strategies `standby` (hot start, default; L76K WAKEUP low = standby, ~20 µA
  datasheet) or `power-down` (VGNSS off, cold start). The Heltec V4 GNSS kit uses this same L76K
  module/pinout, so GPS works without extra configuration (Meshtastic's Heltec V4 target is also
  hardcoded for L76K).
- SX1262: NSS 8, SCK 9, MOSI 10, MISO 11, RST 12, BUSY 13, DIO1 14, TCXO 1.8 V, DIO2 RF switch.
- FEM auto-detected on GPIO2 after powering the FEM rail on GPIO7: GC1109 (CPS GPIO46) or KCT8103L
  (CTX GPIO5). Override with `TRACKER_FEM` in `config/tracker_local.h`.
- `TRACKER_TX_POWER_DBM` is the requested output at the FEM antenna port. `fem_power_convert()`
  applies the Meshtastic 2.7.26 Heltec V4 gain tables (default 27 dBm → 18 dBm SX1262 for GC1109,
  16 dBm for KCT8103L) and clamps the SX1262 setting to −9 dBm.
- 16 MB partition table: `nvs` 0x9000/0x5000, `otadata` 0xe000/0x2000, `ota_0` 0x10000/0x640000,
  `ota_1` 0x650000/0x640000. The `nvs` partition is only for ESP-IDF/BLE internal data; tracker
  settings are not stored there and the firmware never erases it.

## Generated board catalog (other ESP GPS boards)

`boards/meshtastic/` is a checked-in generated import of Meshtastic `v2.7.26.54e0d8d` ESP32 GPS
board descriptions. The platform is pinned and nothing is fetched at build time. The catalog has
51 canonical boards from 65 upstream ESP GPS envs: 38 supported (descriptor generated) and 13
catalog-only with recorded blockers (AXP192/AXP2101 PMU, BQ27220 gauge, IO expanders, `variant.cpp`
hooks or unresolved symbols). Generated PlatformIO environments are included from
`boards/meshtastic/envs.ini`; `heltec_v4` stays in `platformio.ini` as the default environment.

```bash
pio run -e heltec_v4                      # default; unchanged Heltec V4 pinout/behavior
pio run -e esp32c3_super_mini             # one generated board env
pio run -e <board_id>                     # any supported board id from boards/meshtastic/manifest.json
```

The build passes the board's `TRACKER_BOARD_INDEX` (default 0 = `heltec_v4`); radio type/FEM
(GC1109/KCT8103L), GNSS enable/reset/standby pins and battery sensing wiring come from the selected
descriptor. Generated boards cover SX1262/SX1268/LLCC68/RF95 radios. Support/verification state is
recorded per board in `boards/meshtastic/manifest.json`: `catalog-only`, `unverified`,
`compile-tested` (actually built), `bench-tested`, `low-power-verified`, `ota-verified`. Only the
Heltec V4 has documented target hardware; no hardware verification was possible here, generated
boards are unverified on hardware, and only the subset marked `compile-tested` has been built.

To sync from a newer upstream checkout (local checkout + resolved `pio project config --json-output`,
no network/build in the tool), follow [`tools/meshtastic_sync/AGENT_BRIEF.md`](tools/meshtastic_sync/AGENT_BRIEF.md):

```bash
python3 tools/meshtastic_sync/sync_boards.py \
    --source /path/to/meshtastic --pio-json /path/to/pio-config.json --check
```

Remove `--check` to regenerate `boards/meshtastic/` and `boards/mst_*.json`. Generated files are
never hand-edited; reviewed exceptions live only in `boards/meshtastic/overrides.json`. Upstream
Meshtastic board definitions are GPL-3.0 (this repository is GPL-3.0); provenance is recorded in
`manifest.json`.

## Battery, charging and sleep

Pick **one** battery option in `config/tracker_local.h`:

```c
#define TRACKER_BATTERY_TYPE "liion_usb"
```

| Option | Use it for | Battery voltage sense | Low-battery sleep starts at | Recovers at |
| --- | --- | --- | --- | --- |
| `"none"` | USB 5 V adapter, USB power bank, bench supply | No sensing | — | — |
| `"liion_usb"` | 1S Li-ion/LiPo on the Heltec JST connector, charged via USB-C | Heltec on-board divider (GPIO1) | 0 % (3.10 V) | 5 % (3.20 V) |
| `"liion_solar"` | Same 1S Li-ion battery, charged by a 5 V-class panel on the V4 solar input | Heltec on-board divider (GPIO1) | 0 % (3.10 V) | 5 % (3.20 V) |
| `"lead_acid_12v"` | 12 V flooded/wet-cell battery on the external divider | Divider on GPIO6 | 10 % (11.96 V) | 20 % (12.02 V) |
| `"agm_gel_12v"` | 12 V AGM or gel battery on the external divider | Divider on GPIO6 | 10 % (11.88 V) | 20 % (11.96 V) |

Each option also sets the chemistry, OCV curve and protection policy. On the default Heltec V4
these table rows match the board hardware (Li-ion GPIO1/ADC1_CH0 with GPIO37 control; 12 V
explicit divider on GPIO6/ADC1_CH5). On other boards the descriptor supplies the board's ADC wiring,
any reviewed custom pack OCV/absent floor, and control/pull-up settings; the explicit-wiring 12 V
profiles keep their GPIO6/ADC1_CH5 divider wiring. A board with no supported battery ADC requires
`TRACKER_BATTERY_TYPE "none"`. You normally only edit `TRACKER_BATTERY_TYPE`; the other values are
advanced overrides (see `config/tracker_local.example.h` and `docs/hardware/12v-sense.md`).

**Sleep and charging in plain terms**

- **Normal operation**: wake on a timer (900 s), take a GNSS fix and transmit position plus battery
  telemetry, then deep sleep. While moving (> 100 m) it switches to 300 s. On 12 V profiles it
  also switches to 300 s while charging is detected. Fast mode is held for 30 minutes after the
  last movement or charging sample, so a missed GNSS fix or a slow cycle does not drop straight
  back to 900 s.
- **Low battery**: if the battery reads below the cutoff, GNSS and radio transmissions are skipped
  and the battery is rechecked after 60 s, up to 3 times (~3 minutes) to ride out transient sags
  such as engine cranking. If it is still low, the tracker deep sleeps with GNSS, radio and BLE
  off and wakes **once per hour only to check the battery**. Once it reaches the recovery level
  above, normal tracking resumes automatically. This is a recoverable sleep, not a power cut.
- **Hard-off option**: uncomment `#define TRACKER_BATTERY_HARD_OFF 1` to make confirmed low battery
  enter permanent deep sleep until a hardware reset or power cycle instead of hourly rechecks.
- **Custom cutoff**: uncomment `#define TRACKER_BATTERY_LOW_BATT_PCT 10` (0–95; profile default is
  10 for lead-acid/AGM/gel and 0 for Li-ion) to change the low-battery threshold; recovery is
  10 percentage points above it for lead-acid/AGM/gel and 5 for Li-ion.
- **Charging detection**: 12 V flooded/AGM/gel profiles detect charging by voltage (> 13.0 V,
  release < 12.8 V), which works with an alternator or charger. 1S Li-ion profiles leave charging
  detection off by default because a Li-ion charger clamps at 4.2 V, the same as a full resting
  cell; Heltec V4 does not expose a charger/USB status pin to the firmware. With detection off,
  fast 300 s reporting is driven by movement only.
- **Solar**: `"liion_solar"` is for the Heltec V4 solar charging input (SH1.25-2P, 5 V-class panel,
  not a 12 V panel). Charging itself is done by the board hardware; the firmware only sees battery
  voltage. It never permanently sleeps on low battery, so the tracker recovers when the sun
  returns. A 12 V AGM/lead-acid battery needs a separate 12 V solar controller.
- **USB / power bank / no battery**: choose `"none"` for a 5 V USB adapter, USB power bank or
  bench supply; it uses normal timer sleep with no battery telemetry or low-battery protection.
  With `"liion_usb"` and no JST battery fitted, the ~2.2 V reading is treated as absent (no
  telemetry/protection, normal timer cycles). A connected PC USB host additionally enters debug
  mode and stays awake for the console; a dumb 5 V supply or power bank does not.
- **AGM/gel percentages**: the `"agm_gel_12v"` curve is a generic AGM/gel approximation (12.85 V =
  100 % down to 11.80 V = 0 %). If your battery maker publishes a curve, override the OCV table or
  cutoff; voltage-based percentage is only accurate for a rested battery and is approximate under
  load or charging.

## 12 V battery measurement hardware

The 12 V battery is measured with a passive 16.1:1 divider feeding GPIO6 (ADC1_CH5):

- Schematic: [`docs/hardware/heltec-v4-12v-schema.png`](docs/hardware/heltec-v4-12v-schema.png)
  ([SVG](docs/hardware/heltec-v4-12v-schema.svg))
- Stripboard layout: [`docs/hardware/heltec-v4-stripboard.png`](docs/hardware/heltec-v4-stripboard.png)
  ([SVG](docs/hardware/heltec-v4-stripboard.svg))
- Full wiring, test and safety notes: [`docs/hardware/12v-sense.md`](docs/hardware/12v-sense.md)

**BOM**

| Ref | Value | Notes |
| --- | --- | --- |
| R1a | 1 MΩ, 1 %, 0.25 W | upper part of R1 |
| R1b | 510 kΩ, 1 %, 0.25 W | series with R1a; 1.51 MΩ total |
| R2 | 100 kΩ, 1 %, 0.25 W | lower part, to GND |
| C1 | 100 nF, X7R, ≥ 16 V | across R2, near the midpoint |
| D2–D6 | 5× 1N914 / 1N4148 | series clamp, cathode to GND |
| D7 | 1× 1N914 / 1N4148 | optional negative clamp, cathode to GPIO6 |
| F1 | 1 A fuse | slow-blow preferred; 2 A if charger feeds heavy loads |
| MCU | Heltec WiFi LoRa 32 V4 OLED | 3.3 V logic |

Battery+ → F1 → R1a + R1b → GPIO6, with R2 (and C1, D2–D6) from GPIO6 to GND. Battery−, charger,
sense circuit and Heltec share one GND. Select `#define TRACKER_BATTERY_TYPE "lead_acid_12v"` or
`"agm_gel_12v"` in `config/tracker_local.h`; the profile supplies GPIO6 / ADC1_CH5, multiplier
`16.44`, calibrated 2.5 dB ADC, OCV curve, charging 13.0/12.8 V and 10 % low-battery cutoff (with
20 % recovery). Use `TRACKER_BATTERY_ADC_MULTIPLIER` only if you need to recalibrate the divider.
No TVS or reverse-polarity protection is included — see `docs/hardware/12v-sense.md` before
installing.

## Build

PlatformIO Core 6.2.1 runs from the existing pioarduino virtualenv (the `pio` on PATH is an older
Core on Python 3.15 that the pioarduino builder rejects):

```bash
export PATH="$HOME/.venvs/pioarduino/bin:$PATH"
pio run -e heltec_v4                   # build; ESP-IDF 5.5.5 via pioarduino 55.03.312
pio run -e heltec_wireless_tracker_v2  # example generated board env
bash test/host/test.sh                 # host unit tests (14 suites; mesh_frame needs OpenSSL libcrypto)
pio run -e heltec_v4 -t size           # size report
```

Output: `.pio/build/heltec_v4/firmware.bin` (OTA image) and `firmware.factory.bin` (full image at
0x0 including bootloader, partition table and OTA data).

VS Code tasks in `.vscode/tasks.json` prepend `~/.venvs/pioarduino/bin` to PATH automatically:
`Tracker: Build`, `Upload`, `Monitor`, `Upload + Monitor`, `Host tests`, `Size`.
The console is the ESP32-S3 native USB Serial/JTAG port (`/dev/ttyACM*`). `monitor_dtr = 0` and
`monitor_rts = 0` keep the monitor from resetting the chip or holding GPIO0 low. While a USB data
host (PC) is connected the firmware runs in debug mode: it logs to the console, clears/ignores
low-battery protection and stays awake instead of entering deep sleep, so the port stays
available. Dumb 5 V supplies, power banks and the solar input do not trigger this hold; a missing
battery on 5 V is handled by the profile's absent floor (skip telemetry/protection, normal timer
cycles). Unplugging USB (or removing the host) lets it sleep normally; on battery-only power,
deep sleep still disables the USB peripheral until the next reset or power cycle. After changing `sdkconfig.defaults`, delete `sdkconfig.heltec_v4` and
`.pio/build/heltec_v4` so the SDK config and CMake build regenerate from clean defaults.

## Configuration

All tracker settings are compiled into the firmware from one config header; there is no menuconfig
and no tracker configuration in NVS.

- **`config/tracker_local.h`** — local, gitignored copy of the configuration (start from
  `config/tracker_local.example.h`). It holds everything: channel name and PSK (hex: 2/32/64
  digits, or Meshtastic-app base64 decoding to 1/16/32 bytes), frequency/modem settings, hop limit,
  TX power, node number/names, wake intervals, movement threshold, battery flavour
  `TRACKER_BATTERY_TYPE` with optional `TRACKER_BATTERY_LOW_BATT_PCT` / `TRACKER_BATTERY_HARD_OFF`
  and advanced battery overrides (including `TRACKER_BATTERY_ADC_UNIT` and
  `TRACKER_BATTERY_CTRL_PULLUP` for board/override wiring), OTA
  window/progress timeout, GNSS timeouts/strategy, FEM selection. Board selection is the PlatformIO
  environment / `TRACKER_BOARD_INDEX` (default 0 = Heltec V4), not a config macro. Never commit it
  (the PSK is inside); it is compiled into the app image. The template's LoRa defaults are EU_868,
  BW 62.5 kHz / UI "62 kHz", SF 7, CR 5, frequency override 869.618 MHz, hop limit 3,
  TX power 27 dBm, sync 0x2B, preamble 16.
- `src/config.c` validates the compiled settings at boot. If ordinary settings are invalid (e.g.
  empty or malformed PSK, channel name `changeme`, node number 0, out-of-range LoRa settings), the
  firmware logs an error and transmits nothing; a cold boot still opens the authenticated BLE OTA
  window if `TRACKER_OTA_PASSKEY` is a valid 6-digit PIN (100000–999999).
- `TRACKER_OTA_PASSKEY` is validated separately. An invalid/missing PIN disables only BLE OTA (no
  BLE init/advertising) with a non-secret error log; normal tracking continues when the rest of the
  configuration is valid. If both ordinary config and the PIN are invalid, neither TX nor OTA runs
  and USB recovery is required. The PIN is never logged.
- **To change settings**: edit `config/tracker_local.h`, rebuild, and flash or send the new `.bin`
  via BLE OTA. No NVS erase or reset sequence is needed. The OTA image carries its own configuration.
- First-time migration from Meshtastic firmware: back up the existing channel name/PSK, LoRa
  parameters and node number/names, fill `config/tracker_local.h`, then erase the whole chip
  (different bootloader/partition layout) before flashing this firmware:

```bash
pio run -e heltec_v4
pio run -e heltec_v4 -t erase    # first migration only: full chip erase
pio run -e heltec_v4 -t upload
```

On the first boot (power-on or reset button) the device runs one normal cycle and offers the 300 s
BLE OTA window.

## OTA updates

### BLE OTA on Android

1. Install the official app from the
   [Espressif ESP BLE OTA 1.3.0 release](https://github.com/EspressifApps/esp-ble-ota-android/releases/download/1.3.0/ble-ota-1.3.0.apk)
   (`ble-ota-1.3.0.apk`, package `com.espressif.bleota.android`).
   Use **ESP BLE OTA**, not **ESP BLE Provisioning**: the latter is a Wi-Fi provisioning client and
   fails immediately against this OTA-only GATT profile.
2. Build the image with `pio run -e heltec_v4`; the file to upload is
   `.pio/build/heltec_v4/firmware.bin`.
3. Put the `.bin` in the app's directory on the phone:

   ```text
   Android/data/com.espressif.bleota.android/files/BLE-OTA/
   ```

   ESP BLE OTA 1.1.0 and newer can also select the `.bin` directly through the system file picker.
4. Power-cycle or press reset on the tracker and confirm the console reports the 300 s BLE OTA
   window. The device advertises as `nimble-ble-ota`.
5. Within 300 s, open ESP BLE OTA, select `nimble-ble-ota`, connect, and enter the 6-digit
   `TRACKER_OTA_PASSKEY` in Android's pairing dialog. Then pick `firmware.bin` and start the
   transfer. Keep the tracker powered during the update.

- BLE is enabled on a **power-on or reset-pin boot** (`ESP_RST_POWERON` or `ESP_RST_EXT`) for a
  300 s base window. While at least one BLE connection stays active, the window is extended by up
  to 600 s (900 s total hard cap with the default). Disconnecting after the base window ends it
  immediately; reaching the hard cap stops BLE even if still connected. Timer wakes, software
  resets, watchdog resets and brownout resets never open the BLE window.
- The tracker sleeps with BLE off; press reset or power-cycle it to open the window. The device
  advertises with the `espressif/ble_ota` default GAP name `nimble-ble-ota`.
- OTA requires BLE pairing with the 6-digit `TRACKER_OTA_PASSKEY` compiled into the firmware. The
  official ESP BLE OTA app has no PIN field of its own; Android's system pairing dialog prompts for
  the PIN when the app connects (stock app + OS retry; real-phone compatibility must be verified on
  the bench). Wrong/cancelled pairing cannot start an OTA session.
- The tracker stores no bonds or keys in NVS, so each connection requires pairing again. Android may
  retain a stale pairing record; if pairing fails after a tracker reflash, use "Forget device" on
  the phone. The PIN is reusable and has no pairing-attempt throttling; it is not firmware-signature
  verification or protection against flash extraction.
- A new image is marked pending by the bootloader. After the first successful normal cycle it is
  confirmed (`esp_ota_mark_app_valid_cancel_rollback()`); if it fails to boot or never completes a
  cycle, the bootloader rolls back. The new image runs with its own compiled-in config; NVS is
  untouched.
- An interrupted transfer aborts after the 60 s progress timeout (`esp_ota_abort`), resumes
  advertising within the remaining base window if disconnected, and the device sleeps when the
  window closes (immediately on disconnect after the base window, or at the hard cap).
- Shutdown is bounded: the writer has 5 s to exit and NimBLE stop/deinit runs in a helper task with a
  10 s limit. On timeout or failure the firmware restarts (bounded reset, unconfirmed image rolls
  back) instead of sleeping with BLE or a flash write active. The task watchdog (120 s, panic reset)
  covers `app_main`, the OTA writer and the idle tasks; a watchdog reset never opens the BLE window.

## Wake cycle behavior

1. Battery sample (15-sample average). The selected profile supplies OCV, absent floor, low-battery
   cutoff/recovery and charging thresholds; the charging latch updates only when the profile
   enables charging detection (12 V flooded/AGM/gel; disabled by default for 1S Li-ion).
2. Below the profile's absent floor (2600 mV Li-ion USB, 6000 mV 12 V; disabled for solar/none):
   skip telemetry and protection, clear low-battery state, continue normal timer cycles. On a PC
   USB host the separate debug mode ignores low-battery protection and holds the console awake.
   Otherwise low battery (< cutoff): skip GNSS/TX and retry after 60 s; after the initial sample
   plus three low re-checks (4 consecutive low samples), clear the count and enter low-battery deep
   sleep with GNSS/FEM/radio/BLE off and hourly battery-only rechecks. Readings between cutoff and
   recovery stay asleep; at/above recovery (cutoff + 5 % SoC) a normal cycle resumes with the cold
   GNSS timeout. `TRACKER_BATTERY_HARD_OFF 1` makes the confirmed-low sleep permanent instead
   (no timer wakeup until reset/power cycle). A failed measurement while confirming/hibernating
   stays low-power; any sample >= cutoff cancels only the confirmation phase.
3. GNSS fix with timeout (60 s hot / 90 s cold; power-down strategy always uses the cold timeout,
   and a wake recovering after a low-battery/hibernate or invalid-config cycle that powered VGNSS
   off also uses the cold timeout).
4. Send NodeInfo (cold boot + configurable RTC-uptime heartbeat, default 24 h), Position if a valid
   fix exists, Telemetry every normal cycle if the battery measurement succeeded and is not absent
   (device metrics: battery voltage/level and device uptime).
   All packets are broadcast on the configured private channel with the configured hop limit,
   `want_ack=0`, `via_mqtt=0`.
5. Movement reference (last transmitted valid position) updates only after a successful Position TX.
6. Sleep interval: 300 s when charging detection is enabled and latched, moved > 100 m from the
   reference, or within the 30-minute fast hold after the last charging/movement sample; otherwise
   900 s. No fix keeps the charging latch and any active fast hold. Every timer wake runs the same
   single cycle; there are no other tasks.

## Files

- `config/`: `tracker_local.h` (gitignored local config incl. PSK and node identity),
  `tracker_local.example.h` (repo template with placeholders).
- `src/`: `main.c`, `board.c/.h`, `board_power.c/.h`, `config.c/.h`, `state.c/.h`, `battery.c/.h`, `battery_math.c/.h`, `battery_profile.c/.h`, `schedule.c/.h`,
  `gnss.c/.h`, `gnss_parse.c/.h`, `radio.cpp/.h`, `fem_power.c/.h`, `mesh_format.c/.h`,
  `mesh_payload.c/.h`, `mesh_frame.c/.h`, `mesh_tx.c/.h`, `ota.c/.h`, `idf_component.yml`.
- `components/`: vendored `nanopb` 0.4.9.3, Meshtastic 2.7.26 generated protos (GPL-3.0), `minmea`
  (patched `minmea_timegm` for ESP-IDF newlib), `ble_ota` 0.1.18 with authenticated-pairing patches
  (`components/ble_ota/PATCHES.md`), and `RadioLib` 8.0.0 with bounded SX126x BUSY waits
  (`components/RadioLib/PATCHES.md`); `components/README.md` records provenance.
- `boards/meshtastic/`: generated catalog (`manifest.json`, `boards_generated.h`, `envs.ini`,
  partition tables, sdkconfig defaults) plus hand-edited `overrides.json`; `boards/mst_*.json`
  generated board definitions. `tools/meshtastic_sync/sync_boards.py` and
  `tools/meshtastic_sync/AGENT_BRIEF.md` are the import tool and periodic-agent brief.
- `test/host/`: assert-based and Python fixture host tests; `test/host/test.sh` runner.
- `docs/hardware/`: 12 V battery divider schematic, stripboard layout and BOM notes.
- `boards/heltec_v4.json`, `partitions.csv`, `sdkconfig.defaults`, `platformio.ini`, `version.txt`.
- [`DESIGN.md`](DESIGN.md), [`REQUIREMENTS.md`](REQUIREMENTS.md), [`VERIFICATION.md`](VERIFICATION.md).
