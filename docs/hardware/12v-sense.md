# 12 V battery measurement hardware

Passive voltage divider for the Heltec WiFi LoRa 32 V4 (OLED) that connects a 12 V battery to
GPIO6 / ADC1_CH5. No external ADC is needed.

## Diagrams

- [`heltec-v4-12v-schema.svg`](heltec-v4-12v-schema.svg) / [`heltec-v4-12v-schema.png`](heltec-v4-12v-schema.png)
  — electrical schematic.
- [`heltec-v4-stripboard.svg`](heltec-v4-stripboard.svg) / [`heltec-v4-stripboard.png`](heltec-v4-stripboard.png)
  — stripboard placement layout.

## How it works

Battery+ goes through fuse F1 to the divider **R1a + R1b / R2**. The midpoint goes to GPIO6.
C1 (100 nF) sits across R2 and filters noise and ignition spikes. D2–D6 (five 1N914 in series)
clamp the midpoint voltage; D7 is an optional antiparallel diode for negative voltages. The
Heltec is powered by the existing 12 V-to-5 V USB charger; battery−, charger, sense circuit and
Heltec share one GND.

```
R1 = R1a + R1b = 1 MΩ + 510 kΩ = 1.51 MΩ
Divider = (R1 + R2) / R2 = (1.51 MΩ + 100 kΩ) / 100 kΩ = 16.1:1
```

| Battery | Midpoint (GPIO6) |
| --- | --- |
| 12.6 V | 0.783 V |
| 14.4 V | 0.894 V |
| 16.0 V | 0.994 V |

- Divider current at 12.6 V: `12.6 V / 1.61 MΩ ≈ 7.8 µA`
- Filter: `93.8 kΩ × 100 nF → ~17 Hz` cutoff
- The ESP32-S3 ADC uses 2.5 dB attenuation, usable up to about 1.25 V. Keep the input under
  about 18 V for a meaningful measurement (1.12 V at GPIO6). The D2–D6 clamp limits the pin to
  roughly 2.2 V above that, but the measurement is no longer usable.

The firmware default is the `"liion_usb"` flavour (on-board Heltec V4 1S Li-ion: GPIO1 /
ADC1_CH0, divider enable GPIO37, multiplier 5.1205, Li-ion OCV 4190..3100 mV). For the 12 V
divider select one flavour in `config/tracker_local.h`:

```c
#define TRACKER_BATTERY_TYPE "lead_acid_12v"   /* flooded/wet-cell */
/* #define TRACKER_BATTERY_TYPE "agm_gel_12v" */ /* AGM or gel battery */
```

The profile supplies GPIO6 / ADC1_CH5, no control pin, 2.5 dB attenuation, multiplier 16.44, the
OCV table, charging thresholds (> 13.0 V enter / < 12.8 V exit), absent floor 6000 mV, and
low-battery protection at 10 % SoC (cutoff 11.96 V flooded / 11.88 V AGM-gel; recovery 20 % =
12.02 V / 11.96 V) with hourly recovery checks. The AGM/gel curve (12.85 V at 100 % down to
11.80 V at 0 %) is a generic marine approximation; if the battery maker publishes a curve, override
the table or use `TRACKER_BATTERY_LOW_BATT_PCT`. `"none"` disables battery sensing for a 5 V
supply with no battery.

The multiplier **16.44** is calibrated; the nominal resistor ratio is 16.1. If you use different
resistors or calibration, recalculate `(R1a + R1b + R2) / R2` and set the advanced override
`#define TRACKER_BATTERY_ADC_MULTIPLIER ...`. Other advanced overrides are documented in
`config/tracker_local.example.h`.

## Li-ion USB, solar and protection behaviour

- `"liion_usb"`: 1S Li-ion on the JST connector charged from USB-C. Charging detection is disabled
  by default because a Li-ion charger clamps at 4.2 V, equal to a full resting cell; firmware sees
  only VBAT. Absent floor 2600 mV treats a missing battery on 5 V USB (Heltec reads ~2.2 V) as
  external power: no telemetry/protection, normal timer cycles.
- `"liion_solar"`: same cell with a 5 V-class panel on the Heltec V4 SH1.25-2P solar input. Solar
  charging is board hardware; the MCU cannot distinguish it, so charging detection is off and
  absent detection is disabled (deep discharge hibernates and rechecks hourly, allowing recovery).
  Do not connect a 12 V panel; it cannot charge a 12 V AGM/lead-acid battery (use a separate 12 V
  solar controller and the `"lead_acid_12v"`/`"agm_gel_12v"` profile).
- Low-battery sleep default: after 4 low samples (~3 min) the tracker sleeps with GNSS/FEM/radio
  and BLE off, rechecking the battery hourly and resuming at the recovery threshold (+10 % for
  12 V profiles, +5 % for Li-ion). Set
  `#define TRACKER_BATTERY_HARD_OFF 1` for permanent deep sleep until reset/power cycle instead.
  Note this is deep sleep, not disconnection of the 5 V rail.

## Components (BOM)

| Ref | Value | Notes |
| --- | --- | --- |
| R1a | 1 MΩ, 1 %, 0.25 W | upper part of R1 |
| R1b | 510 kΩ, 1 %, 0.25 W | in series with R1a; 1.51 MΩ total |
| R2 | 100 kΩ, 1 %, 0.25 W | lower part, to GND |
| C1 | 100 nF, X7R, ≥ 16 V | 50 V is fine; non-polarized |
| D2–D6 | 5× 1N914 / 1N4148 | in series, anode up, cathode (band) to GND |
| D7 | 1× 1N914 / 1N4148 | optional; cathode (band) to GPIO6, anode to GND |
| F1 | 1 A fuse | slow-blow (T) preferred for charger inrush; 2 A if the charger also feeds heavy loads |
| MCU | Heltec WiFi LoRa 32 V4 OLED | 3.3 V logic, ESP32-S3 |
| Stripboard | 2.54 mm pitch, ≥ 30 columns × 4 adjacent tracks | ~73.7 × 7.62 mm grid, excluding cut edges |

Prefer 1 % resistors. With 5 % parts the ratio can be off by a few percent; for voltage display
that is usually acceptable, but it can be calibrated by changing `TRACKER_BATTERY_ADC_MULTIPLIER`.

## Stripboard layout

Use 2.54 mm pitch stripboard with at least 30 columns and 4 consecutive horizontal tracks. The
layout is a topological placement diagram, not a to-scale drill template.

| Track | Net | Connections |
| --- | --- | --- |
| A | +12 V after F1 | R1a top; USB charger 12 V+ input |
| B | intermediate node | R1a bottom and R1b top |
| C | sense point | R1b bottom, R2 top, C1, D7 cathode and GPIO6 |
| D | GND | R2, C1, D7 anode, battery−, charger GND and Heltec GND |

Component placements from the component side:

| Part | Between tracks | Column (from component side) |
| --- | --- | ---: |
| R1a, 1 MΩ | A–B | 7 |
| R1b, 510 kΩ | B–C | 11 |
| R2, 100 kΩ | C–D | 16 |
| C1, 100 nF X7R | C–D | 20 |
| D7, 1N914, optional | C–D | 24; cathode band to C |

All four copper tracks stay continuous; no track cuts are needed for this layout.

## Wiring and testing

1. Build the divider on a small board. Measure R1a + R1b and R2 with a multimeter. Place C1
   close to the midpoint and keep the wire to GPIO6 short.
2. Connect battery+ through F1 to R1a; battery− to common GND. Leave GPIO6 disconnected.
3. Test with a **fused 12–13 V supply**: the midpoint must be `Vin / 16.1` (≈ 0.78 V at
   12.6 V). Never exceed 3.3 V.
4. Check diode orientation: D2–D6 cathode bands point to GND; D7 cathode points to GPIO6 and
   anode to GND.
5. Power off, connect the midpoint to GPIO6 and GND to Heltec GND. Power the Heltec via USB.
6. Check with a multimeter that the charger's 12 V− input is connected to its USB− output.
   Only then do battery, charger and Heltec share the same GND. If not, use a different charger
   or an isolated supply; otherwise the Heltec GND floats and the measurement is unreliable.
7. Read telemetry battery voltage and adjust `TRACKER_BATTERY_ADC_MULTIPLIER` if needed.

## Safety notes

- **No TVS.** This design is not protected against automotive load-dump or heavy 12 V surges.
  For a permanent installation, add an SMBJ18A/P6KE18A across the 12 V input (after F1) or use an
  automotive-grade adapter.
- **No reverse-polarity protection.** Never connect the battery backwards; the charger and
  Heltec can be damaged. A series Schottky or ideal-diode MOSFET adds protection but costs
  voltage drop and parts.
- **D2–D6 are not a precision clamp.** At these small currents they conduct around 2–2.5 V.
  They protect the GPIO6 pin, not the USB charger or the 12 V side.
- **D7 is a silicon diode** and clamps negative voltages around −0.7 V. The ESP32 pin absolute
  maximum is −0.3 V; with R1 current limiting this is a practical compromise. A Schottky (e.g.
  BAT54) clamps lower. D7 can be omitted.
- **Select the right 12 V flavour.** The firmware defaults to `"liion_usb"`; with the 12 V divider
  set `TRACKER_BATTERY_TYPE` to `"lead_acid_12v"` (flooded) or `"agm_gel_12v"` so the OCV curve
  and protection thresholds match the battery. OCV voltage reflects rested state of charge only;
  under charger/load it is approximate.
- **GPIO6 is the OLED variant.** On the TFT variant GPIO6 may be used for something else.
- The divider is permanently across the battery: about 7.8 µA.
- The ADC is less linear at the top of its range; ESP32-S3 calibration and the multiplier mostly
  compensate for this.
