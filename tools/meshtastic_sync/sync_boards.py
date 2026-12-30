#!/usr/bin/env python3
"""Embed Meshtastic upstream ESP32 GPS board descriptions in this repository.

The sync is a one-way, checked-in import.  It never submits a build or touches
the network: the caller provides a local upstream checkout and the resolved
`pio project config --json-output` file.

Example (from the repository root):
  python3 tools/meshtastic_sync/sync_boards.py \
      --source /path/to/meshtastic --pio-json /path/to/pio-config.json
  python3 tools/meshtastic_sync/sync_boards.py ... --check
"""

from __future__ import annotations

import argparse
import collections
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

GENERATOR_NAME = "meshtastic_sync"
GENERATOR_VERSION = "1.0.0"
UPSTREAM_REPO = "https://github.com/meshtastic/firmware"
UPSTREAM_TAG = "v2.7.26.54e0d8d"
VERIFICATION_TIERS = (
    "unverified",
    "compile-tested",
    "bench-tested",
    "low-power-verified",
    "ota-verified",
)

# Explicit canonical IDs. Unlisted boards use their normalized environment name.
CANONICAL_IDS = {
    "heltec-v4": "heltec_v4",
    "heltec-v4-tft": "heltec_v4",
    "heltec-v4-r8-oled": "heltec_v4_r8",
    "heltec-v4-r8-tft": "heltec_v4_r8",
    "heltec-wireless-tracker": "heltec_wireless_tracker",
    "heltec-wireless-tracker-V1-0": "heltec_wireless_tracker_v1_0",
    "heltec-wireless-tracker-v2": "heltec_wireless_tracker_v2",
    "tracksenger": "tracksenger",
    "tracksenger-lcd": "tracksenger",
    "tracksenger-oled": "tracksenger",
    "mesh-tab-3-2-IPS-capacitive": "mesh_tab",
    "mesh-tab-3-2-IPS-resistive": "mesh_tab",
    "mesh-tab-3-2-TN-resistive": "mesh_tab",
    "mesh-tab-3-5-IPS-capacitive": "mesh_tab",
    "mesh-tab-3-5-IPS-resistive": "mesh_tab",
    "mesh-tab-3-5-TN-resistive": "mesh_tab",
    "mesh-tab-4-0-IPS-capacitive": "mesh_tab",
    "heltec_capsule_sensor_v3": "heltec_capsule_sensor_v3",
    "seeed-xiao-s3": "seeed_xiao_s3",
    "seeed-sensecap-indicator": "seeed_sensecap_indicator",
    "seeed-sensecap-indicator-tft": "seeed_sensecap_indicator",
    "rak11200": "rak11200",
    "rak3312": "rak3312",
    "rak_wismesh_tap_v2": "rak_wismesh_tap_v2",
    "rak_wismesh_tap_v2-tft": "rak_wismesh_tap_v2",
    "m5stack-cardputer-adv": "m5stack_cardputer_adv",
    "m5stack-core": "m5stack_core",
    "m5stack-unitc6l": "m5stack_unitc6l",
    "t-deck": "t_deck",
    "t-deck-tft": "t_deck",
    "t-deck-pro": "t_deck_pro",
    "t-deck-pro-v1_1": "t_deck_pro_v1_1",
    "tlora-pager": "tlora_pager",
    "tlora-pager-tft": "tlora_pager",
    "tlora-t3s3-epaper": "tlora_t3s3_epaper",
    "tlora-t3s3-epaper-inkhud": "tlora_t3s3_epaper_inkhud",
    "t-beam-1w": "t_beam_1w",
    "t-beam-s3-core": "tbeam_s3_core",
    "t-watch-s3": "t_watch_s3",
    "t-eth-elite": "t_eth_elite",
    "t-energy-s3_e22": "t_energy_s3_e22",
    "t5s3-epaper-v2": "t5s3_epaper_v2",
    "t5s3_epaper_inkhud": "t5s3_epaper_inkhud",
    "hydra": "hydra",
    "meshtastic-diy-v1": "meshtastic_diy_v1",
    "station-g1": "station_g1",
    "station-g2": "station_g2",
    "station-g3": "station_g3",
}

# Built-in PlatformIO board metadata used when upstream has no boards/<board>.json.
# (flash_mb, flash_mode, flash_freq, f_cpu, f_flash)
BUILTIN_BOARDS = {
    "esp32-c3-devkitm-1": (4, "qio", "80M", "160000000L", "80000000L"),
    "esp32-s3-devkitc-1": (8, "qio", "80M", "240000000L", "80000000L"),
    "esp32doit-devkit-v1": (4, "dio", "40M", "240000000L", "40000000L"),
    "esp32s3box": (16, "qio", "80M", "240000000L", "80000000L"),
    "esp32-c6-devkitc-1": (8, "qio", "80M", "160000000L", "80000000L"),
    "heltec_wifi_lora_32": (4, "dio", "40M", "240000000L", "40000000L"),
    "heltec_wifi_lora_32_V2": (8, "dio", "40M", "240000000L", "40000000L"),
    "heltec_wifi_lora_32_V3": (8, "qio", "80M", "240000000L", "80000000L"),
    "m5stack-core-esp32": (4, "qio", "80M", "240000000L", "80000000L"),
    "m5stack-stamps3": (8, "qio", "80M", "240000000L", "80000000L"),
    "pico32": (4, "dio", "40M", "240000000L", "40000000L"),
}

SOC_ADC_MAPS = {
    "esp32": {
        1: {36: 0, 37: 1, 38: 2, 39: 3, 32: 4, 33: 5, 34: 6, 35: 7},
        2: {4: 0, 0: 1, 2: 2, 15: 3, 13: 4, 12: 5, 14: 6, 27: 7, 25: 8, 26: 9},
    },
    "esp32s3": {
        1: {g: g - 1 for g in range(1, 11)},
        2: {g: g - 11 for g in range(11, 21)},
    },
    "esp32c3": {1: {g: g for g in range(0, 5)}, 2: {5: 0}},
    "esp32c6": {1: {g: g for g in range(0, 7)}},
}

SOC_C = {
    "esp32": "TRACKER_BOARD_SOC_ESP32",
    "esp32s3": "TRACKER_BOARD_SOC_ESP32S3",
    "esp32c3": "TRACKER_BOARD_SOC_ESP32C3",
    "esp32c6": "TRACKER_BOARD_SOC_ESP32C6",
}

PARTITIONS = {
    4: "# 4 MB flash, two OTA slots; app size is validated by the build.\n"
       "# Name,   Type, SubType, Offset,   Size,     Flags\n"
       "nvs,      data, nvs,     0x9000,   0x5000,\n"
       "otadata,  data, ota,     0xe000,   0x2000,\n"
       "ota_0,    app,  ota_0,   0x10000,  0x1e0000,\n"
       "ota_1,    app,  ota_1,   0x1f0000, 0x1e0000,\n",
    8: "# 8 MB flash, two OTA slots.\n"
       "# Name,   Type, SubType, Offset,   Size,     Flags\n"
       "nvs,      data, nvs,     0x9000,   0x5000,\n"
       "otadata,  data, ota,     0xe000,   0x2000,\n"
       "ota_0,    app,  ota_0,   0x10000,  0x3f0000,\n"
       "ota_1,    app,  ota_1,   0x400000, 0x3f0000,\n",
    16: "# 16 MB flash, two OTA slots.\n"
        "# Name,   Type, SubType, Offset,   Size,     Flags\n"
        "nvs,      data, nvs,     0x9000,   0x5000,\n"
        "otadata,  data, ota,     0xe000,   0x2000,\n"
        "ota_0,    app,  ota_0,   0x10000,  0x640000,\n"
        "ota_1,    app,  ota_1,   0x650000, 0x640000,\n",
}

ESP_ARCHES = {
    "esp32",
    "esp32s2",
    "esp32s3",
    "esp32c3",
    "esp32c6",
    "esp32h2",
}

# Macro names evaluated by a host probe.  Only macros present in the
# preprocessor output are emitted, so missing optional symbols are harmless.
PROBE_SYMBOLS = [
    # GNSS
    "GPS_RX_PIN", "GPS_TX_PIN", "PIN_GPS_EN", "GPS_WAKEUP_PIN",
    "PIN_GPS_STANDBY", "PIN_GPS_RESET", "GPS_EN_ACTIVE", "GPS_RESET_MODE",
    "GPS_BAUDRATE",
    # Radio pins / options
    "LORA_SCK", "LORA_MISO", "LORA_MOSI", "LORA_CS", "LORA_RESET",
    "LORA_DIO0", "LORA_DIO1", "LORA_DIO2", "LORA_DIO3",
    "SX126X_CS", "SX126X_DIO1", "SX126X_BUSY", "SX126X_RESET",
    "SX126X_RXEN", "SX126X_TXEN", "SX126X_ANT_SW",
    "SX126X_POWER_EN", "SX126X_MAX_POWER", "SX126X_PA_RAMP_US",
    "LORA_RXEN", "LORA_TXEN",
    "RF95_IRQ", "RF95_CS", "RF95_RESET", "RF95_DIO1",
    "RF95_TXEN", "RF95_RXEN",
    "LR1121_CS", "LR1121_DIO1", "LR1121_BUSY", "LR1121_RESET",
    "SX128X_CS", "SX128X_DIO1", "SX128X_BUSY", "SX128X_RESET",
    # Rails / board hooks
    "VEXT_ENABLE", "VEXT_ON_VALUE", "PIN_POWER_EN", "LORA_EN",
    "LORA_PA_POWER", "LORA_GC1109_PA_EN", "LORA_GC1109_PA_TX_EN",
    "LORA_KCT8103L_PA_CSD", "LORA_KCT8103L_PA_CTX",
    "LORA_CS_GPIO", "LORA_POWER_EN",
    # Battery
    "BATTERY_PIN", "ADC_CTRL", "ADC_CTRL_ENABLED", "VEXT_ON_VALUE",
    "BAT_MEASURE_ADC_UNIT", "NUM_CELLS",
]

PROBE_FLOAT_SYMBOLS = [
    "ADC_MULTIPLIER", "SX126X_DIO3_TCXO_VOLTAGE",
]

RAW_MACRO_NAMES = [
    "ADC_CHANNEL", "ADC_ATTENUATION", "ADC_CTRL_ENABLED", "ADC_USE_PULLUP",
    "BAT_MEASURE_ADC_UNIT", "OCV_ARRAY", "NUM_CELLS", "CELL_TYPE_LION",
    "CELL_TYPE_LIFEPO4", "ABSENT_MV", "BATTERY_ABSENT_MV",
    "GPS_EN_ACTIVE", "GPS_RESET_MODE", "GPS_BAUDRATE", "GPS_BAUDRATE_FIXED",
    "GPS_DEFAULT_NOT_PRESENT", "GPS_WAKEUP_PIN",
    "VEXT_ENABLE", "VEXT_ON_VALUE", "PIN_POWER_EN", "LORA_EN",
    "SX126X_POWER_EN", "SX126X_ANT_SW", "SX126X_MAX_POWER",
    "SX126X_PA_RAMP_US", "SX126X_DIO2_AS_RF_SWITCH",
    "SX126X_DIO3_TCXO_VOLTAGE", "SX126X_RXEN", "SX126X_TXEN",
    "LORA_RXEN", "LORA_TXEN", "TCXO_OPTIONAL",
    "HAS_LORA_FEM", "USE_KCT8103L_PA", "USE_GC1109_PA",
    "HAS_PMU", "HAS_AXP192", "HAS_AXP2101", "HAS_BQ27220",
    "USE_SX1262", "USE_SX1268", "USE_LLCC68", "USE_RF95",
    "USE_SX1280", "USE_SX1281", "USE_LR1121",
    "USE_RF95_RFO", "RF95_IRQ", "RF95_RESET", "RF95_DIO1",
    "RF95_TXEN", "RF95_RXEN", "RF95_PA_EN", "RF95_TCXO",
    "EXT_CHRG_DETECT", "BATTERY_CHARGING_INV",
]


class SyncError(Exception):
    pass


def load_config_json(path: Path) -> dict[str, dict[str, Any]]:
    raw = json.loads(path.read_text())
    sections: dict[str, dict[str, Any]] = {}
    for entry in raw:
        if not isinstance(entry, list) or len(entry) != 2:
            continue
        name, items = entry
        if not isinstance(items, list):
            continue
        values: dict[str, Any] = {}
        for pair in items:
            if isinstance(pair, list) and len(pair) == 2:
                values[pair[0]] = pair[1]
        sections[name] = values
    return sections


def split_build_flags(value: Any) -> list[str]:
    if not value:
        return []
    if isinstance(value, str):
        parts = [value]
    else:
        parts = [str(v) for v in value]
    text = " ".join(parts)
    try:
        return shlex.split(text, posix=True)
    except ValueError:
        return text.split()


def parse_build_flags(tokens: list[str]) -> tuple[list[str], list[str]]:
    includes: list[str] = []
    defines: list[str] = []
    i = 0
    while i < len(tokens):
        tok = tokens[i]
        if tok == "-I" and i + 1 < len(tokens):
            includes.append(tokens[i + 1])
            i += 2
        elif tok.startswith("-I") and len(tok) > 2:
            includes.append(tok[2:])
            i += 1
        elif tok == "-D" and i + 1 < len(tokens):
            defines.append(tokens[i + 1])
            i += 2
        elif tok.startswith("-D") and len(tok) > 2:
            defines.append(tok[2:])
            i += 1
        else:
            i += 1
    return includes, defines


def find_variant_dir(upstream: Path, includes: list[str]) -> Path | None:
    for inc in includes:
        cand = (upstream / inc).resolve()
        if cand.is_dir() and (cand / "variant.h").is_file():
            return cand
    return None


def write_stub_headers(stub_dir: Path) -> None:
    stub_dir.mkdir(parents=True, exist_ok=True)
    (stub_dir / "Arduino.h").write_text(
        "#pragma once\n"
        "#include <stdint.h>\n"
        "#include <stddef.h>\n"
        "#define HIGH 1\n"
        "#define LOW 0\n"
        "#define INPUT 0\n"
        "#define OUTPUT 1\n"
        "#define INPUT_PULLUP 2\n"
        "#define INPUT_PULLDOWN 3\n"
        "#define ADC_ATTEN_DB_0 0\n"
        "#define ADC_ATTEN_DB_2_5 1\n"
        "#define ADC_ATTEN_DB_6 2\n"
        "#define ADC_ATTEN_DB_11 3\n"
        "#define ADC_ATTEN_DB_12 3\n"
        "#define ADC_1 1\n"
        "#define ADC_2 2\n"
        "#define ADC_0 0\n"
        "#define RADIOLIB_NC -1\n"
        "#define NOT_A_PIN -1\n"
        "#define NO_PIN -1\n"
        "#ifndef __cplusplus\n"
        "typedef unsigned char byte;\n"
        "#endif\n"
    )


def parse_pins_consts(variant_dir: Path) -> list[str]:
    """Extract simple static const pin values from pins_arduino.h.

    The Arduino build auto-includes this header; our host probes deliberately
    do not compile external SOC headers, so inject only literal consts that
    variant.h itself does not declare (which would collide with -D).
    """
    header = variant_dir / "pins_arduino.h"
    variant = variant_dir / "variant.h"
    if not header.is_file():
        return []
    variant_text = variant.read_text(errors="replace") if variant.is_file() else ""
    declared = set(re.findall(
        r"(?:static\s+)?const\s+[A-Za-z_][\w:]*\s+([A-Za-z_]\w*)\s*=",
        variant_text,
    ))
    declared |= set(re.findall(r"#\s*define\s+([A-Za-z_]\w*)\b", variant_text))
    defines: list[str] = []
    for raw_line in header.read_text(errors="replace").splitlines():
        line = re.sub(r"//.*", "", raw_line).strip()
        m = re.match(
            r"(?:static\s+)?const\s+[A-Za-z_][\w:]*\s+([A-Za-z_]\w*)\s*=\s*([^;]+);",
            line,
        )
        if not m:
            continue
        name, expr = m.group(1), m.group(2).strip()
        if name in declared:
            continue
        if not re.fullmatch(r"[A-Za-z0-9_xX()+\-*/<>&|~ .]+", expr):
            continue
        defines.append(f"{name}={expr}")
    return defines


def macro_dict_from_preprocessor(
    upstream: Path, variant_dir: Path, includes: list[str], defines: list[str],
    stub_dir: Path, cc: str, cxx_flags: list[str],
) -> dict[str, str]:
    include_dirs = [str(variant_dir), str(stub_dir), str(upstream / "src/platform/esp32")]
    for inc in includes:
        p = (upstream / inc).resolve()
        if p.is_dir():
            include_dirs.append(str(p))
    probe = "probe_extract.cpp"
    with tempfile.TemporaryDirectory(prefix="mst-sync-pre-") as td:
        tmp = Path(td)
        source = ['#include "Arduino.h"', '#include "variant.h"',
                  '#include "architecture.h"', '#include "RF95Configuration.h"']
        (tmp / probe).write_text("\n".join(source) + "\n")
        cmd = [cc, "-E", "-dM", "-x", "c++", *cxx_flags, "-I", str(upstream / "src")]
        for d in include_dirs:
            cmd += ["-I", d]
        for d in parse_pins_consts(variant_dir) + defines:
            cmd += ["-D", d]
        cmd.append(str(tmp / probe))
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
        if proc.returncode != 0:
            raise SyncError("preprocessor failed: " + proc.stderr.strip()[-2000:])
        macros: dict[str, str] = {}
        for line in proc.stdout.splitlines():
            if not line.startswith("#define "):
                continue
            rest = line[len("#define "):]
            if not rest or rest[0] == '\n':
                continue
            # Object-like macro only; skip function-like macros.
            if "(" in rest.split(None, 1)[0]:
                continue
            parts = rest.split(None, 1)
            name = parts[0]
            value = parts[1].strip() if len(parts) > 1 else ""
            macros[name] = value
        return macros


def probe_values(
    upstream: Path, variant_dir: Path, includes: list[str], defines: list[str],
    stub_dir: Path, macros: dict[str, str], cxx: str, cxx_flags: list[str],
) -> tuple[dict[str, int], dict[str, float], list[str]]:
    wanted = [s for s in PROBE_SYMBOLS if s in macros and macros[s].strip()]
    wanted_float = [s for s in PROBE_FLOAT_SYMBOLS if s in macros and macros[s].strip()]
    unresolved: list[str] = []
    if not wanted and not wanted_float:
        return {}, {}, unresolved
    include_dirs = [str(variant_dir), str(stub_dir), str(upstream / "src/platform/esp32"),
                    str(upstream / "src")]
    for inc in includes:
        p = (upstream / inc).resolve()
        if p.is_dir():
            include_dirs.append(str(p))
    pins_defines = parse_pins_consts(variant_dir)
    with tempfile.TemporaryDirectory(prefix="mst-sync-probe-") as td:
        tmp = Path(td)
        active = list(wanted)
        active_float = list(wanted_float)
        for _ in range(80):
            code = [
                "#include <stdio.h>",
                "#include <stdint.h>",
                '#include "Arduino.h"',
                '#include "variant.h"',
                '#include "architecture.h"',
                '#include "RF95Configuration.h"',
                "int main(void) {",
            ]
            line_map: dict[int, str] = {}
            for sym in active:
                code.append(f'  printf("{sym}=%lld\\n", (long long)({sym}));')
                line_map[len(code)] = sym
            for sym in active_float:
                code.append(f'  printf("F_{sym}=%.7g\\n", (double)({sym}));')
                line_map[len(code)] = sym
            code.extend(["  return 0;", "}"])
            src = tmp / "probe.cpp"
            src.write_text("\n".join(code) + "\n")
            exe = tmp / "probe"
            cmd = [cxx, "-std=gnu++17", "-w", *cxx_flags]
            for d in include_dirs:
                cmd += ["-I", d]
            for d in pins_defines + defines:
                cmd += ["-D", d]
            cmd += [str(src), "-o", str(exe)]
            proc = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
            if proc.returncode == 0:
                run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
                if run.returncode != 0:
                    raise SyncError("probe execution failed: " + run.stderr[-1000:])
                values: dict[str, int] = {}
                floats: dict[str, float] = {}
                for line in run.stdout.splitlines():
                    if "=" in line:
                        k, v = line.split("=", 1)
                        if k.startswith("F_"):
                            floats[k[2:]] = float(v)
                        else:
                            values[k] = int(v)
                return values, floats, unresolved
            bad: set[str] = set()
            for err_line in proc.stderr.splitlines():
                m = re.search(r"probe\.cpp:(\d+):", err_line)
                if m:
                    sym = line_map.get(int(m.group(1)))
                    if sym:
                        bad.add(sym)
            if not bad:
                raise SyncError(
                    "probe compile failed: " + proc.stderr.strip()[-2000:]
                )
            unresolved.extend(sorted(bad))
            active = [s for s in active if s not in bad]
            active_float = [s for s in active_float if s not in bad]
            if not active and not active_float:
                return {}, {}, unresolved
    raise SyncError("probe compile did not converge")


def parse_hw_enum(proto_header: Path) -> dict[str, int]:
    text = proto_header.read_text()
    m = re.search(
        r"typedef enum _meshtastic_HardwareModel \{(.*?)\}\s*meshtastic_HardwareModel;",
        text, re.S,
    )
    if not m:
        raise SyncError(f"HardwareModel enum not found in {proto_header}")
    out: dict[str, int] = {}
    for name, num in re.findall(r"meshtastic_HardwareModel_([A-Za-z0-9_]+)\s*=\s*(\d+)", m.group(1)):
        out[name] = int(num)
    return out


def extract(upstream: Path, config_path: Path, proto_header: Path, cc: str, cxx: str,
            verbose: bool = False) -> dict[str, Any]:
    sections = load_config_json(config_path)
    hw_enum = parse_hw_enum(proto_header)
    with tempfile.TemporaryDirectory(prefix="mst-sync-stub-") as stub_td:
        stub_dir = Path(stub_td)
        write_stub_headers(stub_dir)
        env_names = sorted(k[4:] for k in sections if k.startswith("env:"))
        arch_counts: dict[str, int] = {}
        for env_name in env_names:
            env = sections["env:" + env_name]
            arch = str(env.get("custom_meshtastic_architecture", "")).strip()
            arch_counts[arch] = arch_counts.get(arch, 0) + 1
        if verbose:
            print("architectures:", arch_counts, file=sys.stderr)

        candidates = []
        errors = []
        for env_name in env_names:
            env = sections["env:" + env_name]
            arch = str(env.get("custom_meshtastic_architecture", "")).strip()
            tokens = split_build_flags(env.get("build_flags"))
            includes, defines = parse_build_flags(tokens)
            variant_dir = find_variant_dir(upstream, includes)
            is_esp = arch.replace("-", "") in ESP_ARCHES
            if variant_dir is not None:
                rel_parts = variant_dir.relative_to(upstream.resolve()).parts
                if len(rel_parts) >= 2 and rel_parts[0] == "variants" and rel_parts[1].startswith("esp32"):
                    is_esp = True
            if not is_esp:
                continue
            if variant_dir is None:
                errors.append({"env": env_name, "error": "variant.h not found in env include paths"})
                continue
            try:
                macros = macro_dict_from_preprocessor(
                    upstream, variant_dir, includes, defines, stub_dir, cc, []
                )
                gps_rx = macros.get("GPS_RX_PIN", "").strip()
                gps_tx = macros.get("GPS_TX_PIN", "").strip()
                if not gps_rx or not gps_tx:
                    continue
                values, floats, unresolved = probe_values(
                    upstream, variant_dir, includes, defines, stub_dir,
                    macros, cxx, [],
                )
                hw_vendor_macro = macros.get("HW_VENDOR", "").strip()
                hw_vendor = hw_vendor_macro
                if hw_vendor.startswith("meshtastic_HardwareModel_"):
                    hw_vendor = hw_vendor[len("meshtastic_HardwareModel_"):]
                meta_model = env.get("custom_meshtastic_hw_model")
                soc = arch.replace("-", "")
                if soc not in ESP_ARCHES:
                    rel = variant_dir.relative_to(upstream.resolve()).parts
                    soc = rel[1] if len(rel) >= 2 and rel[0] == "variants" else "unknown"
                candidates.append({
                    "env": env_name,
                    "arch": arch,
                    "soc": soc,
                    "variant_dir": str(variant_dir.relative_to(upstream.resolve())),
                    "has_variant_cpp": (variant_dir / "variant.cpp").is_file(),
                    "metadata": {
                        k: env.get(k)
                        for k in (
                            "custom_meshtastic_display_name",
                            "custom_meshtastic_hw_model",
                            "custom_meshtastic_hw_model_slug",
                            "custom_meshtastic_architecture",
                            "custom_meshtastic_partition_scheme",
                            "custom_meshtastic_support_level",
                            "custom_meshtastic_actively_supported",
                            "board",
                            "board_level",
                            "board_upload.flash_size",
                            "board_upload.maximum_size",
                            "board_build.partitions",
                        )
                    },
                    "has_hw_model_meta": meta_model is not None,
                    "hw_vendor": hw_vendor,
                    "hw_vendor_value": hw_enum.get(hw_vendor),
                    "hw_model_meta": int(meta_model) if meta_model not in (None, "") else None,
                    "hw_model_enum": hw_enum,
                    "radio_macros": {
                        k: macros[k] for k in (
                            "USE_SX1262", "USE_SX1268", "USE_LLCC68",
                            "USE_RF95", "USE_SX1280", "USE_LR1121",
                            "USE_SX1281", "USE_SX1276", "USE_SX1278",
                        ) if k in macros
                    },
                    "raw_macros": {k: macros.get(k) for k in RAW_MACRO_NAMES},
                    "values": values,
                    "floats": floats,
                    "unresolved": unresolved,
                    "gps_rx_raw": gps_rx,
                    "gps_tx_raw": gps_tx,
                })
            except Exception as exc:  # fail closed, keep diagnostic
                errors.append({"env": env_name, "error": str(exc)})
                if verbose:
                    print(f"ERROR {env_name}: {exc}", file=sys.stderr)

    return {
        "upstream": {
            "repository": UPSTREAM_REPO,
            "tag": UPSTREAM_TAG,
        },
        "candidates": candidates,
        "errors": errors,
    }


def canonical_id_for_env(env: str, overrides: dict[str, Any]) -> str:
    env_override = overrides.get("envs", {}).get(env, {})
    if isinstance(env_override, dict) and env_override.get("canonical_id"):
        return str(env_override["canonical_id"])
    if env in CANONICAL_IDS:
        return CANONICAL_IDS[env]
    return re.sub(r"[^a-z0-9]+", "_", env.lower()).strip("_")


def parse_flash_mb(value: Any) -> int | None:
    if value is None:
        return None
    if isinstance(value, (int, float)):
        # PlatformIO upload.maximum_size is bytes; small values are MB.
        if value >= 1024 * 1024:
            return int(value) // (1024 * 1024)
        return int(value)
    m = re.search(r"(\d+)\s*MB", str(value), re.I)
    return int(m.group(1)) if m else None


def freq_token(value: Any) -> str:
    if value is None:
        return "80M"
    s = str(value).strip().rstrip("L")
    m = re.match(r"(\d+)", s)
    if not m:
        return "80M"
    n = int(m.group(1))
    if n >= 1_000_000:
        return f"{n // 1_000_000}M"
    return s


def board_source_info(upstream: Path, board_name: str | None, soc: str) -> tuple[dict[str, Any] | None, str | None, str | None]:
    if not board_name:
        return None, None, "missing_board_name"
    src = upstream / "boards" / f"{board_name}.json"
    if src.is_file():
        try:
            data = json.loads(src.read_text())
        except json.JSONDecodeError as exc:
            return None, None, f"invalid_board_json:{exc}"
        if not isinstance(data, dict):
            return None, None, "invalid_board_json:root"
        data.setdefault("build", {})
        data["build"].setdefault("mcu", soc)
        return data, f"upstream/boards/{board_name}.json", None
    if board_name in BUILTIN_BOARDS:
        flash_mb, mode, freq, f_cpu, f_flash = BUILTIN_BOARDS[board_name]
        return {
            "build": {
                "core": "esp32",
                "f_cpu": f_cpu,
                "f_flash": f_flash,
                "flash_mode": mode,
                "mcu": soc,
            },
            "frameworks": ["arduino", "espidf"],
            "name": board_name,
            "upload": {
                "flash_size": f"{flash_mb}MB",
                "maximum_size": flash_mb * 1024 * 1024,
                "speed": 460800,
            },
        }, f"platformio-builtin:{board_name}", None
    return None, None, "unknown_board_definition"


def resolve_flash_mb(c: dict[str, Any], board_data: dict[str, Any] | None) -> int | None:
    meta = c["metadata"]
    raw = c["raw_macros"]
    candidates: list[int | None] = [
        parse_flash_mb(meta.get("board_upload.flash_size")),
        parse_flash_mb(meta.get("custom_meshtastic_partition_scheme")),
        parse_flash_mb((board_data or {}).get("upload", {}).get("flash_size")),
        parse_flash_mb(meta.get("board_upload.maximum_size")),
    ]
    m = re.search(r"_(\d+)MB", str(meta.get("board_build.partitions") or ""), re.I)
    if m:
        candidates.append(int(m.group(1)))
    for mb in candidates:
        if mb in (4, 8, 16):
            return mb
    return None


def parse_atten_db(raw: str | None) -> float:
    if not raw:
        return 12.0
    s = str(raw)
    if "2_5" in s or "2.5" in s:
        return 2.5
    if "6" in s:
        return 6.0
    if "11" in s or "12" in s:
        return 12.0
    if "0" in s:
        return 0.0
    return 12.0


def map_battery_adc(soc: str, gpio: int, raw_channel: str | None, unit_hint: int) -> tuple[int, int] | None:
    maps = SOC_ADC_MAPS.get(soc, {})
    token = (raw_channel or "").strip()
    m = re.match(r"ADC([12])_(?:GPIO(\d+)_CHANNEL|CHANNEL_(\d+))$", token)
    if m:
        unit = int(m.group(1))
        if m.group(3) is not None:
            return unit - 1, int(m.group(3))
        if maps.get(unit, {}).get(gpio) is None:
            return None
        return unit - 1, maps[unit][gpio]
    if token:
        return None
    preferred = unit_hint + 1
    if maps.get(preferred, {}).get(gpio) is not None:
        return unit_hint, maps[preferred][gpio]
    found = [(u - 1, ch) for u, gm in maps.items() if (ch := gm.get(gpio)) is not None]
    if len(found) == 1:
        return found[0]
    return None


def analyze_candidate(c: dict[str, Any], cid: str, upstream: Path,
                      overrides: dict[str, Any], hw_enum: dict[str, int]) -> dict[str, Any]:
    env = c["env"]
    meta = c["metadata"]
    vals = c["values"]
    floats = c["floats"]
    raw = c["raw_macros"]
    blockers: list[str] = []
    notes: list[str] = []

    def iv(name: str, default: Any = None) -> Any:
        return vals[name] if name in vals else default

    # Hardware model: metadata wins; architecture macro is the fallback.
    meta_model = meta.get("custom_meshtastic_hw_model")
    hw_value: int | None = None
    hw_source = ""
    if meta_model not in (None, ""):
        try:
            hw_value = int(meta_model)
            hw_source = "metadata"
        except (TypeError, ValueError):
            blockers.append("invalid_hw_model_metadata")
    else:
        hw_value = c.get("hw_vendor_value")
        hw_source = "architecture"
    num_to_name = {v: k for k, v in hw_enum.items()}
    if hw_value is None:
        blockers.append("unresolved_hw_model")
        hw_name = "UNKNOWN"
    elif hw_value not in num_to_name:
        blockers.append(f"hw_model_not_in_vendored_enum:{hw_value}")
        hw_name = f"UNKNOWN_{hw_value}"
    else:
        hw_name = num_to_name[hw_value]
    if c.get("unresolved"):
        blockers.append("unresolved_symbols:" + ",".join(c["unresolved"]))

    variant_cpp = bool(c.get("has_variant_cpp"))
    variant_cpp_text = ""
    if variant_cpp:
        p = upstream / c["variant_dir"] / "variant.cpp"
        if p.is_file():
            variant_cpp_text = p.read_text(errors="replace")
        if re.search(r"\b(?:earlyInitVariant|variant_shutdown)\b", variant_cpp_text):
            blockers.append("variant_cpp_hook")
        elif re.search(r"\b(?:Wire|Wire1|XPowers|XL9555|PCA9557|PI4IO|BQ27220)\b", variant_cpp_text):
            blockers.append("board_expander_or_gauge_hook")
        elif variant_cpp_text.strip():
            # Any non-trivial variant.cpp setup waits for a reviewed override.
            blockers.append("variant_cpp_hook")
    for key in ("HAS_PMU", "HAS_AXP192", "HAS_AXP2101", "HAS_BQ27220"):
        if raw.get(key) is not None:
            blockers.append(f"unsupported_power_{key.lower()}")
    if raw.get("HAS_BQ27220") is not None and "unsupported_power_has_bq27220" not in blockers:
        blockers.append("unsupported_power_has_bq27220")

    # GNSS: all candidate environments were filtered on resolved GPS pins.
    gnss_rx = iv("GPS_RX_PIN")
    gnss_tx = iv("GPS_TX_PIN")
    if not isinstance(gnss_rx, int) or not isinstance(gnss_tx, int) or gnss_rx < 0 or gnss_tx < 0:
        blockers.append("gnss_pins_unresolved")
        gnss_rx, gnss_tx = 0, 0
    baud = iv("GPS_BAUDRATE", 9600)
    if not isinstance(baud, int) or baud < 1200 or baud > 921600:
        blockers.append("gnss_baud_invalid")
        baud = 9600
    en_pin = iv("PIN_GPS_EN")
    wakeup_as_enable = False
    if not isinstance(en_pin, int) or en_pin < 0:
        en_pin = iv("GPS_WAKEUP_PIN")
        wakeup_as_enable = isinstance(en_pin, int) and en_pin >= 0
    if not isinstance(en_pin, int) or en_pin < 0:
        en_pin = -1
    if wakeup_as_enable:
        notes.append("GPS_WAKEUP_PIN treated as GPS enable active-high; hardware unverified")
    en_active_high = bool(iv("GPS_EN_ACTIVE", 1))
    reset_pin = iv("PIN_GPS_RESET", -1)
    if not isinstance(reset_pin, int) or reset_pin < 0:
        reset_pin = -1
    reset_assert_high = bool(iv("GPS_RESET_MODE", 1))
    standby_pin = iv("PIN_GPS_STANDBY", -1)
    if not isinstance(standby_pin, int) or standby_pin < 0:
        standby_pin = -1
    gnss_desc = {
        "rx": gnss_rx, "tx": gnss_tx, "baud": baud,
        "enable_pin": en_pin, "enable_active_high": en_active_high,
        "reset_pin": reset_pin, "reset_assert_high": reset_assert_high,
        "standby_pin": standby_pin,
        "optional": raw.get("GPS_DEFAULT_NOT_PRESENT") is not None,
    }
    if gnss_desc["optional"]:
        notes.append("GPS_DEFAULT_NOT_PRESENT: GPS module is optional on this board")

    # Rails.
    def rail_pin(name: str) -> int:
        v = iv(name, -1)
        return v if isinstance(v, int) and v >= 0 else -1

    vext_pin = rail_pin("VEXT_ENABLE")
    vext_managed = vext_pin >= 0
    vext_on_high = bool(iv("VEXT_ON_VALUE", 0)) if vext_pin >= 0 else False
    rails_desc = {
        "vext_pin": vext_pin,
        "vext_on_high": vext_on_high,
        "vext_managed": vext_managed,
        "pin_power_en": rail_pin("PIN_POWER_EN"),
        "sx_power_en": rail_pin("SX126X_POWER_EN"),
        "ant_sw": rail_pin("SX126X_ANT_SW"),
        "lora_en": rail_pin("LORA_EN"),
    }

    # FEM.
    has_fem = any(raw.get(k) is not None for k in
                   ("HAS_LORA_FEM", "USE_KCT8103L_PA", "USE_GC1109_PA")) or (
        isinstance(iv("LORA_PA_POWER"), int) and iv("LORA_PA_POWER") >= 0)
    fem_desc = {"kind": "none", "pa_power": -1, "gc_csd": -1, "gc_tx_en": -1,
                "kct_csd": -1, "kct_ctx": -1}
    if has_fem:
        pa = rail_pin("LORA_PA_POWER")
        gcsd = rail_pin("LORA_GC1109_PA_EN")
        gtx = rail_pin("LORA_GC1109_PA_TX_EN")
        kcsd = rail_pin("LORA_KCT8103L_PA_CSD")
        kctx = rail_pin("LORA_KCT8103L_PA_CTX")
        has_gc = gcsd >= 0 and gtx >= 0
        has_kct = kcsd >= 0 and kctx >= 0
        if has_gc and has_kct:
            kind = "both"
        elif has_kct:
            kind = "kct"
        elif has_gc:
            kind = "gc"
        else:
            kind = None
            blockers.append("fem_pins_unresolved")
        if kind:
            fem_desc = {"kind": kind, "pa_power": pa, "gc_csd": gcsd, "gc_tx_en": gtx,
                        "kct_csd": kcsd, "kct_ctx": kctx}

    # Radio candidates in Meshtastic 2.7.26 probe order: RF95, SX1262, SX1268, LLCC68.
    allowed_tcxo = {16: 1.6, 17: 1.7, 18: 1.8, 22: 2.2, 24: 2.4, 27: 2.7, 30: 3.0, 33: 3.3}
    radios: list[dict[str, Any]] = []
    sck, miso, mosi = iv("LORA_SCK"), iv("LORA_MISO"), iv("LORA_MOSI")
    if not all(isinstance(v, int) and v >= 0 for v in (sck, miso, mosi)):
        blockers.append("radio_spi_pins_unresolved")

    def add_sx(radio_type: str) -> None:
        cs = iv("SX126X_CS", iv("LORA_CS", -1))
        irq = iv("SX126X_DIO1", iv("LORA_DIO1", -1))
        rst = iv("SX126X_RESET", iv("LORA_RESET", -1))
        busy = iv("SX126X_BUSY", -1)
        rxen = iv("SX126X_RXEN", iv("LORA_RXEN", -1))
        txen = iv("SX126X_TXEN", iv("LORA_TXEN", -1))
        for n, v in (("cs", cs), ("dio1", irq), ("rst", rst), ("busy", busy),
                     ("rxen", rxen), ("txen", txen), ("sck", sck), ("miso", miso), ("mosi", mosi)):
            if not isinstance(v, int):
                blockers.append(f"radio_{n}_unresolved")
                return
        if cs < 0 or irq < 0 or sck < 0 or miso < 0 or mosi < 0:
            blockers.append("radio_required_pins_missing")
            return
        tcxo_v = floats.get("SX126X_DIO3_TCXO_VOLTAGE", 0.0)
        tcxo_tenths = int(round(float(tcxo_v) * 10)) if tcxo_v else 0
        if tcxo_tenths and tcxo_tenths not in allowed_tcxo:
            blockers.append(f"unsupported_tcxo_voltage:{tcxo_v}")
            return
        max_power = iv("SX126X_MAX_POWER", 22)
        if not isinstance(max_power, int) or max_power < -9 or max_power > 22:
            blockers.append("radio_max_power_invalid")
            return
        ramp = iv("SX126X_PA_RAMP_US", 0)
        if not isinstance(ramp, int) or ramp < 0 or ramp > 255:
            blockers.append("radio_pa_ramp_invalid")
            return
        radios.append({
            "type": radio_type,
            "sck": sck, "miso": miso, "mosi": mosi, "cs": cs,
            "irq": irq, "rst": rst, "busy": busy,
            "rxen": rxen, "txen": txen,
            "dio2_rf_switch": raw.get("SX126X_DIO2_AS_RF_SWITCH") is not None,
            "tcxo_optional": raw.get("TCXO_OPTIONAL") is not None,
            "tcxo_tenths_v": tcxo_tenths,
            "rf95_rfo": False,
            "max_power": max_power,
            "pa_ramp": ramp,
        })

    if raw.get("USE_RF95") is not None:
        if raw.get("RF95_TCXO") is not None:
            blockers.append("rf95_tcxo_hook")
        cs = iv("LORA_CS", iv("RF95_CS", -1))
        irq = iv("RF95_IRQ", iv("LORA_DIO0", -1))
        rst = iv("RF95_RESET", iv("LORA_RESET", -1))
        rxen = iv("RF95_RXEN", -1)
        txen = iv("RF95_TXEN", -1)
        if not all(isinstance(v, int) for v in (cs, irq, rst, rxen, txen, sck, miso, mosi)):
            blockers.append("rf95_pins_unresolved")
        elif cs < 0 or irq < 0 or sck < 0 or miso < 0 or mosi < 0:
            blockers.append("rf95_required_pins_missing")
        else:
            radios.append({
                "type": "rf95", "sck": sck, "miso": miso, "mosi": mosi, "cs": cs,
                "irq": irq, "rst": rst, "busy": -1,
                "rxen": rxen if rxen >= 0 else -1,
                "txen": txen if txen >= 0 else -1,
                "dio2_rf_switch": False, "tcxo_optional": False, "tcxo_tenths_v": 0,
                "rf95_rfo": raw.get("USE_RF95_RFO") is not None,
                "max_power": 20, "pa_ramp": 0,
            })
    if raw.get("USE_SX1262") is not None:
        add_sx("sx1262")
    if raw.get("USE_SX1268") is not None:
        add_sx("sx1268")
    if raw.get("USE_LLCC68") is not None:
        add_sx("llcc68")
    ignored_radios = [k[4:].lower() for k in ("USE_SX1280", "USE_SX1281", "USE_LR1121")
                      if raw.get(k) is not None]
    if not radios:
        if ignored_radios:
            blockers.append("unsupported_radio:" + ",".join(ignored_radios))
        else:
            blockers.append("no_supported_radio")
    elif ignored_radios:
        notes.append("ignores additional unsupported radio macros: " + ",".join(ignored_radios))

    # Battery ADC (gauges/PMUs were already flagged above).
    battery_pin = iv("BATTERY_PIN")
    battery_desc: dict[str, Any] = {
        "kind": "none", "adc_unit": 0, "adc_channel": 0, "gpio": 0,
        "ctrl_pin": -1, "ctrl_active_high": False, "ctrl_pullup": False,
        "atten_db": 0.0, "multiplier": 1.0, "has_custom_ocv": False,
        "ocv_mv": [], "absent_mv": 0,
    }
    if isinstance(battery_pin, int) and battery_pin >= 0:
        if battery_pin > 48:
            blockers.append("battery_gpio_invalid")
        unit_hint = 1 if iv("BAT_MEASURE_ADC_UNIT", 1) == 2 else 0
        mapped = map_battery_adc(c["soc"], battery_pin, raw.get("ADC_CHANNEL"), unit_hint)
        if mapped is None:
            blockers.append("battery_adc_unmapped")
            unit, channel = 0, 0
        else:
            unit, channel = mapped
        atten = parse_atten_db(raw.get("ADC_ATTENUATION"))
        mult = floats.get("ADC_MULTIPLIER", 2.0)
        if not isinstance(mult, (int, float)) or mult <= 0:
            blockers.append("battery_multiplier_invalid")
            mult = 2.0
        ctrl = iv("ADC_CTRL", -1)
        ctrl = ctrl if isinstance(ctrl, int) and ctrl >= 0 else -1
        ctrl_pullup = raw.get("ADC_USE_PULLUP") is not None
        ctrl_active_high = bool(iv("ADC_CTRL_ENABLED", 1))
        num_cells = iv("NUM_CELLS", 1)
        try:
            num_cells = int(num_cells or 1)
        except (TypeError, ValueError):
            num_cells = 1
        if num_cells < 1 or num_cells > 16:
            blockers.append("battery_num_cells_invalid")
            num_cells = 1
        ocv_raw = raw.get("OCV_ARRAY")
        has_custom_ocv = ocv_raw is not None or num_cells > 1
        ocv_pack: list[int] = []
        absent_mv = 2600
        if has_custom_ocv:
            cells: list[int]
            if ocv_raw is not None:
                try:
                    cells = [int(x.strip()) for x in str(ocv_raw).split(",") if x.strip()]
                except ValueError:
                    blockers.append("battery_ocv_unparseable")
                    cells = []
            else:
                cells = [4190, 4050, 3990, 3890, 3800, 3720, 3630, 3530, 3420, 3300, 3100]
            if cells:
                if len(cells) < 2 or len(cells) > 16:
                    blockers.append("battery_ocv_point_count")
                elif any(cells[i - 1] <= cells[i] for i in range(1, len(cells))):
                    blockers.append("battery_ocv_not_descending")
                else:
                    ocv_pack = [x * num_cells for x in cells]
                    absent_mv = max(0, (cells[-1] - 500) * num_cells)
        battery_desc = {
            "kind": "adc", "adc_unit": unit, "adc_channel": channel, "gpio": battery_pin,
            "ctrl_pin": ctrl, "ctrl_active_high": ctrl_active_high, "ctrl_pullup": ctrl_pullup,
            "atten_db": atten, "multiplier": float(mult),
            "has_custom_ocv": has_custom_ocv, "ocv_mv": ocv_pack, "absent_mv": absent_mv,
        }

    # Board metadata / flash size / board JSON.
    board_name = meta.get("board")
    board_data, board_provenance, board_err = board_source_info(upstream, board_name, c["soc"])
    if board_err:
        blockers.append(board_err)
    flash_mb = resolve_flash_mb(c, board_data)
    if flash_mb is None:
        blockers.append("unknown_flash_size")
    display_name = meta.get("custom_meshtastic_display_name") or c["env"]
    boot_build = (board_data or {}).get("build", {})
    flash_mode = str(boot_build.get("flash_mode") or ("dio" if c["soc"] == "esp32" else "qio")).lower()
    flash_freq = freq_token(boot_build.get("f_flash"))

    board_ov = overrides.get("boards", {}).get(cid, {})
    env_ov = overrides.get("envs", {}).get(env, {})
    verification = "unverified"
    if isinstance(board_ov, dict):
        if board_ov.get("verification") is not None:
            verification = str(board_ov["verification"])
            if verification not in VERIFICATION_TIERS:
                raise SyncError(f"board {cid}: invalid verification tier {verification!r}")
        if board_ov.get("display_name"):
            display_name = str(board_ov["display_name"])
        if board_ov.get("block_reason"):
            blockers.append(str(board_ov["block_reason"]))
        if board_ov.get("vext_managed") is False:
            rails_desc["vext_pin"] = -1
            rails_desc["vext_managed"] = False
        if board_ov.get("notes"):
            notes.extend(str(x) for x in board_ov["notes"])
    if isinstance(env_ov, dict):
        if env_ov.get("block_reason"):
            blockers.append(str(env_ov["block_reason"]))
        if env_ov.get("notes"):
            notes.extend(str(x) for x in env_ov["notes"])

    # Stable de-duplication while preserving first occurrence order.
    blockers = list(dict.fromkeys(blockers))
    fields = {
        "id": cid,
        "display_name": display_name,
        "hw_model": hw_value,
        "hw_model_name": hw_name,
        "hw_model_source": hw_source,
        "hw_vendor": c.get("hw_vendor"),
        "hw_vendor_value": c.get("hw_vendor_value"),
        "soc": c["soc"],
        "flash_mb": flash_mb,
        "flash_mode": flash_mode,
        "flash_freq": flash_freq,
        "board": board_name,
        "variant": c["variant_dir"],
        "gnss": gnss_desc,
        "rails": rails_desc,
        "fem": fem_desc,
        "radios": radios,
        "battery": battery_desc,
        "notes": notes,
        "blockers": blockers,
    }
    return {
        "env": env,
        "canonical_id": cid,
        "status": "supported" if not blockers else "catalog-only",
        "verification": verification,
        "blockers": blockers,
        "fields": fields,
        "board_data": board_data,
        "board_provenance": board_provenance,
    }


def c_bool(value: bool) -> str:
    return "true" if value else "false"


def c_str(value: str) -> str:
    return json.dumps(value)


def c_float(value: float) -> str:
    text = f"{float(value):.7g}"
    if not any(ch in text for ch in ".eE"):
        text += ".0"
    return text + "f"


def generate_header(boards: list[dict[str, Any]], upstream_commit: str | None) -> str:
    lines = [
        "/* Generated by tools/meshtastic_sync/sync_boards.py. Do not edit by hand. */",
        f"/* Upstream: {UPSTREAM_REPO} @ {UPSTREAM_TAG} ({upstream_commit or 'unknown'}) */",
        "/* Upstream Meshtastic board definitions are GPL-3.0; see boards/meshtastic/manifest.json. */",
        "#ifndef MESHTASTIC_BOARDS_GENERATED_H",
        "#define MESHTASTIC_BOARDS_GENERATED_H",
        "",
        '#include "board.h"',
        "",
        "static const tracker_board_t g_boards[] = {",
    ]
    for b in boards:
        f = b["fields"]
        radios = f["radios"]
        fem = f["fem"]
        g = f["gnss"]
        r = f["rails"]
        bat = f["battery"]
        batt = f["battery"]
        lines.extend([
            "    {",
            f"        .id = {c_str(f['id'])},",
            f"        .display_name = {c_str(f['display_name'])},",
            f"        .hw_model = {int(f['hw_model']) if f['hw_model'] is not None else 255},",
            f"        .flash_mb = {int(f['flash_mb']) if f['flash_mb'] is not None else 0},",
            f"        .soc = {SOC_C.get(f['soc'], 'TRACKER_BOARD_SOC_ESP32')},",
            "        .rails = {",
            f"            .vext_pin = {r['vext_pin']}, .vext_on_high = {c_bool(r['vext_on_high'])}, .vext_managed = {c_bool(r['vext_managed'])},",
            f"            .pin_power_en = {r['pin_power_en']}, .sx_power_en = {r['sx_power_en']},",
            f"            .ant_sw = {r['ant_sw']}, .lora_en = {r['lora_en']},",
            "        },",
            "        .fem = {",
            f"            .kind = { {'none': 'TRACKER_FEM_KIND_NONE', 'both': 'TRACKER_FEM_KIND_BOTH', 'gc': 'TRACKER_FEM_KIND_GC1109', 'kct': 'TRACKER_FEM_KIND_KCT8103L'}.get(fem['kind'], 'TRACKER_FEM_KIND_NONE') },",
            f"            .pa_power = {fem['pa_power']}, .gc_csd = {fem['gc_csd']}, .gc_tx_en = {fem['gc_tx_en']},",
            f"            .kct_csd = {fem['kct_csd']}, .kct_ctx = {fem['kct_ctx']},",
            "        },",
            f"        .radio_count = {len(radios)},",
            "        .radios = {",
        ])
        for rad in radios:
            type_c = {"rf95": "TRACKER_RADIO_RF95", "sx1262": "TRACKER_RADIO_SX1262",
                      "sx1268": "TRACKER_RADIO_SX1268", "llcc68": "TRACKER_RADIO_LLCC68"}[rad["type"]]
            lines.extend([
                "            {",
                f"                .type = {type_c}, .sck = {rad['sck']}, .miso = {rad['miso']}, .mosi = {rad['mosi']},",
                f"                .cs = {rad['cs']}, .irq = {rad['irq']}, .rst = {rad['rst']}, .busy = {rad['busy']},",
                f"                .rxen = {rad['rxen']}, .txen = {rad['txen']},",
                f"                .dio2_rf_switch = {c_bool(rad['dio2_rf_switch'])}, .tcxo_optional = {c_bool(rad['tcxo_optional'])},",
                f"                .tcxo_tenths_v = {rad['tcxo_tenths_v']}, .rf95_rfo = {c_bool(rad['rf95_rfo'])},",
                f"                .max_power = {rad['max_power']}, .pa_ramp = {rad['pa_ramp']},",
                "            },",
            ])
        lines.extend([
            "        },",
            "        .gnss = {",
            f"            .rx = {g['rx']}, .tx = {g['tx']}, .baud = {g['baud']},",
            f"            .enable_pin = {g['enable_pin']}, .enable_active_high = {c_bool(g['enable_active_high'])},",
            f"            .reset_pin = {g['reset_pin']}, .reset_assert_high = {c_bool(g['reset_assert_high'])},",
            f"            .standby_pin = {g['standby_pin']}, .optional = {c_bool(g['optional'])},",
            "        },",
            "        .battery = {",
            f"            .kind = {'TRACKER_BATTERY_KIND_ADC' if batt['kind'] == 'adc' else 'TRACKER_BATTERY_KIND_NONE'},",
            f"            .adc_unit = {batt['adc_unit']}, .adc_channel = {batt['adc_channel']}, .gpio = {batt['gpio']},",
            f"            .ctrl_pin = {batt['ctrl_pin']}, .ctrl_active_high = {c_bool(batt['ctrl_active_high'])},",
            f"            .ctrl_pullup = {c_bool(batt['ctrl_pullup'])},",
            f"            .atten_db = {c_float(batt['atten_db'])}, .multiplier = {c_float(batt['multiplier'])},",
            f"            .has_custom_ocv = {c_bool(batt['has_custom_ocv'])},",
        ])
        if batt["ocv_mv"]:
            vals = ", ".join(str(int(x)) for x in batt["ocv_mv"])
            lines.append(f"            .ocv_mv = {{ {vals} }},")
        lines.extend([
            f"            .absent_mv = {int(batt['absent_mv'])},",
            "        },",
            "    },",
        ])
    lines.extend([
        "};",
        "static const size_t g_board_count = sizeof(g_boards) / sizeof(g_boards[0]);",
        "",
        "#endif",
        "",
    ])
    return "\n".join(lines)


def generate_sdkconfig(f: dict[str, Any], partition_rel: str) -> str:
    soc = f["soc"]
    flash_mb = f["flash_mb"]
    lines = [
        f"# Generated for {f['id']} from Meshtastic {UPSTREAM_TAG}. Do not edit by hand.",
        f'CONFIG_IDF_TARGET="{soc}"',
        f"CONFIG_ESPTOOLPY_FLASHSIZE_{flash_mb}MB=y",
        f"CONFIG_ESPTOOLPY_FLASHMODE_{str(f['flash_mode']).upper()}=y",
        f"CONFIG_ESPTOOLPY_FLASHFREQ_{str(f['flash_freq']).upper()}=y",
        "CONFIG_PARTITION_TABLE_CUSTOM=y",
        f'CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="{partition_rel}"',
        "CONFIG_FREERTOS_HZ=1000",
        "CONFIG_BT_ENABLED=y",
        "CONFIG_BT_NIMBLE_ENABLED=y",
        "CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=8192",
        "CONFIG_BT_NIMBLE_STATIC_PASSKEY=y",
        "CONFIG_OTA_WITHOUT_SECURITY=y",
        "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y",
        "CONFIG_ESP_TASK_WDT_TIMEOUT_S=120",
    ]
    if soc in ("esp32s3", "esp32c3", "esp32c6"):
        lines += [
            "CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y",
            "CONFIG_ESP_CONSOLE_SECONDARY_NONE=y",
        ]
    else:
        lines += [
            "CONFIG_ESP_CONSOLE_UART_DEFAULT=y",
            "CONFIG_ESP_CONSOLE_UART_BAUDRATE=115200",
        ]
    return "\n".join(lines) + "\n"


def render_generation(upstream: Path, config_path: Path, proto_header: Path,
                      out_dir: Path, overrides: dict[str, Any],
                      cc: str, cxx: str, verbose: bool = False) -> tuple[dict[str, str], dict[str, Any]]:
    result = extract(upstream, config_path, proto_header, cc, cxx, verbose)
    if result["errors"]:
        raise SyncError("extraction failed: " + json.dumps(result["errors"], sort_keys=True))
    if not result["candidates"]:
        raise SyncError("no ESP32 GPS candidates extracted")
    hw_enum = parse_hw_enum(proto_header)
    repo_root = out_dir.parent.parent
    files: dict[str, str] = {}
    env_entries: dict[str, dict[str, Any]] = {}
    by_canonical: dict[str, list[dict[str, Any]]] = collections.defaultdict(list)
    for c in result["candidates"]:
        cid = canonical_id_for_env(c["env"], overrides)
        a = analyze_candidate(c, cid, upstream, overrides, hw_enum)
        by_canonical[cid].append(a)
        env_entries[c["env"]] = {
            "board_id": cid,
            "status": a["status"],
            "blockers": sorted(set(a["blockers"])),
            "variant": c["variant_dir"],
        }
    # Ensure every env in a canonical group agrees on the descriptor.
    canonical_entries: list[dict[str, Any]] = []
    for cid in sorted(by_canonical):
        group = by_canonical[cid]
        supported = [g for g in group if g["status"] == "supported"]
        if supported:
            def hardware_sig(g: dict[str, Any]) -> str:
                fields = {k: v for k, v in g["fields"].items()
                          if k not in ("display_name", "variant", "notes", "blockers")}
                return json.dumps(fields, sort_keys=True)

            sig0 = hardware_sig(supported[0])
            if any(hardware_sig(g) != sig0 for g in supported[1:]):
                raise SyncError(f"canonical board {cid} has inconsistent descriptors for envs "
                                + ",".join(g["env"] for g in supported))
            entry = dict(supported[0])
            entry["upstream_envs"] = sorted(g["env"] for g in group)
            entry["status"] = "supported"
            entry["blockers"] = sorted(set(b for g in group for b in g["blockers"]))
        else:
            entry = dict(group[0])
            entry["upstream_envs"] = sorted(g["env"] for g in group)
            entry["status"] = "catalog-only"
            entry["blockers"] = sorted(set(b for g in group for b in g["blockers"]))
        canonical_entries.append(entry)

    supported_entries = [e for e in canonical_entries if e["status"] == "supported"]
    # Heltec V4 must stay at index 0 (the default when TRACKER_BOARD_INDEX is not set).
    supported_entries.sort(key=lambda e: (0 if e["canonical_id"] == "heltec_v4" else 1, e["canonical_id"]))
    index_by_id = {e["canonical_id"]: i for i, e in enumerate(supported_entries)}
    if "heltec_v4" not in index_by_id:
        raise SyncError("heltec_v4 descriptor missing; default board index 0 must be Heltec V4")

    upstream_commit = None
    try:
        p = subprocess.run(["git", "-C", str(upstream), "rev-parse", "HEAD"],
                           capture_output=True, text=True, timeout=10)
        if p.returncode == 0:
            upstream_commit = p.stdout.strip()
    except Exception:
        pass
    commit_source = "git"
    if not upstream_commit:
        # The pinned tag ends with the short commit in upstream's tag naming.
        m = re.search(r"\.([0-9a-f]{7,40})$", UPSTREAM_TAG)
        upstream_commit = m.group(1) if m else None
        commit_source = "tag_suffix_short_sha"

    out_rel = out_dir.relative_to(repo_root).as_posix()
    manifest_boards: list[dict[str, Any]] = []
    used_partition_sizes: set[int] = set()
    reported_boards: list[dict[str, Any]] = []
    for e in canonical_entries:
        f = e["fields"]
        is_supported = e["status"] == "supported"
        if is_supported:
            idx = index_by_id[e["canonical_id"]]
            reported_boards.append(e)
            used_partition_sizes.add(int(f["flash_mb"]))
            out_board_name = f"mst_{f['id']}"
            if f["id"] != "heltec_v4":
                # Generated board JSON with our partition table and CMake defaults.
                base = json.loads(json.dumps(e["board_data"] or {}))
                build = base.setdefault("build", {})
                upload = base.setdefault("upload", {})
                build["mcu"] = f["soc"]
                build["flash_mode"] = f["flash_mode"]
                freq = str(f["flash_freq"])
                if freq.endswith("M"):
                    build["f_flash"] = f"{int(freq[:-1]) * 1000000}L"
                else:
                    build["f_flash"] = freq
                build["f_cpu"] = build.get("f_cpu", "240000000L")
                build["partitions"] = f"{out_rel}/partitions_{f['flash_mb']}mb.csv"
                build["cmake_extra_args"] = (
                    f"-DSDKCONFIG_DEFAULTS={out_rel}/sdkconfig.{f['id']}.defaults "
                    f"-DTRACKER_BOARD_INDEX={idx}"
                )
                upload["flash_size"] = f"{f['flash_mb']}MB"
                upload["maximum_size"] = int(f["flash_mb"]) * 1024 * 1024
                upload.setdefault("maximum_ram_size", 327680)
                upload.setdefault("speed", 460800)
                base["name"] = f"{f['display_name']} ({f['id']})"
                base.setdefault("url", UPSTREAM_REPO)
                base.setdefault("vendor", "Meshtastic")
                files[f"boards/{out_board_name}.json"] = json.dumps(base, indent=2, sort_keys=True) + "\n"
                files[f"{out_rel}/sdkconfig.{f['id']}.defaults"] = generate_sdkconfig(
                    f, f"{out_rel}/partitions_{f['flash_mb']}mb.csv")
            manifest_entries_extra = {
                "index": idx,
                "env": None if f["id"] == "heltec_v4" else f["id"],
                "board_json": "boards/heltec_v4.json" if f["id"] == "heltec_v4" else f"boards/{out_board_name}.json",
                "sdkconfig_defaults": "sdkconfig.defaults" if f["id"] == "heltec_v4" else f"{out_rel}/sdkconfig.{f['id']}.defaults",
                "verification": e.get("verification", "unverified"),
            }
        else:
            manifest_entries_extra = {"index": None, "env": None, "board_json": None,
                                      "sdkconfig_defaults": None, "verification": "catalog-only"}
        manifest_boards.append({
            "id": f["id"],
            "display_name": f["display_name"],
            "status": e["status"],
            "upstream_envs": e["upstream_envs"],
            "upstream_variant": f["variant"],
            "upstream_board": f["board"],
            "soc": f["soc"],
            "flash_mb": f["flash_mb"],
            "hw_model": {"value": f["hw_model"], "name": f["hw_model_name"],
                         "source": f["hw_model_source"]},
            "blockers": e["blockers"],
            "notes": sorted(set(f["notes"])),
            "descriptor": f if is_supported else None,
            **manifest_entries_extra,
        })

    boards_header = generate_header(supported_entries, upstream_commit)
    files[f"{out_rel}/boards_generated.h"] = boards_header
    for mb in sorted(used_partition_sizes):
        files[f"{out_rel}/partitions_{mb}mb.csv"] = PARTITIONS[mb]

    env_lines = [
        "; Generated by tools/meshtastic_sync/sync_boards.py. Do not edit by hand.",
        "; Included from platformio.ini via extra_configs. Heltec V4 stays in platformio.ini.",
        "",
    ]
    for e in supported_entries:
        f = e["fields"]
        if f["id"] == "heltec_v4":
            continue
        env_lines.extend([
            f"[env:{f['id']}]",
            "platform = https://github.com/pioarduino/platform-espressif32/releases/download/55.03.312-1/platform-espressif32.zip",
            f"board = mst_{f['id']}",
            "framework = espidf",
            "monitor_speed = 115200",
            "monitor_dtr = 0",
            "monitor_rts = 0",
            f"; Upstream envs: {', '.join(e['upstream_envs'])}",
            "",
        ])
    files[f"{out_rel}/envs.ini"] = "\n".join(env_lines)

    manifest = {
        "schema": 1,
        "generator": {"name": GENERATOR_NAME, "version": GENERATOR_VERSION},
        "upstream": {
            "repository": UPSTREAM_REPO,
            "tag": UPSTREAM_TAG,
            "commit": upstream_commit,
            "commit_source": commit_source,
            "license": "GPL-3.0 (upstream Meshtastic firmware); this repository is GPL-3.0",
            "source_pinning": "Generated from a checked-out upstream tree and resolved pio config JSON; never fetched at build time.",
        },
        "summary": {
            "upstream_esp_gps_envs": len(result["candidates"]),
            "canonical_boards": len(canonical_entries),
            "supported_boards": len(supported_entries),
            "catalog_only_boards": len(canonical_entries) - len(supported_entries),
        },
        "boards": manifest_boards,
        "envs": env_entries,
    }
    files[f"{out_rel}/manifest.json"] = json.dumps(manifest, indent=2, sort_keys=True) + "\n"
    files[f"{out_rel}/boards_generated.h"] = boards_header
    return files, manifest


def check_stale_generated(repo_root: Path, expected: dict[str, str]) -> list[str]:
    bad: list[str] = []
    for p in sorted((repo_root / "boards").glob("mst_*.json")):
        rel = p.relative_to(repo_root).as_posix()
        if rel not in expected:
            bad.append(f"stale generated file: {rel}")
    return bad


def write_generated(repo_root: Path, files: dict[str, str]) -> None:
    for rel, content in sorted(files.items()):
        p = repo_root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(content)
    for p in sorted((repo_root / "boards").glob("mst_*.json")):
        rel = p.relative_to(repo_root).as_posix()
        if rel not in files:
            p.unlink()


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source", type=Path, help="local upstream checkout")
    ap.add_argument("--pio-json", type=Path, help="resolved pio project config JSON")
    ap.add_argument("--proto-header", type=Path,
                    default=Path(__file__).resolve().parents[2] /
                    "components/meshtastic_proto/include/meshtastic/mesh.pb.h")
    ap.add_argument("--out", type=Path,
                    default=Path(__file__).resolve().parents[2] / "boards/meshtastic",
                    help="output directory for generated catalog files")
    ap.add_argument("--check", action="store_true",
                    help="verify deterministic regeneration and files on disk; write nothing")
    ap.add_argument("--report", type=Path, help="(development) write extraction report JSON")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args(argv)
    if not args.source or not args.pio_json:
        ap.error("--source and --pio-json are required")
    cc = os.environ.get("CC", "cc")
    cxx = os.environ.get("CXX", "g++")
    source = args.source.resolve()
    pio_json = args.pio_json.resolve()
    proto = args.proto_header.resolve()
    out = args.out.resolve()
    overrides_path = out / "overrides.json"
    overrides = {"schema": 1, "boards": {}, "envs": {}}
    if overrides_path.is_file():
        overrides = json.loads(overrides_path.read_text())
    try:
        files1, manifest1 = render_generation(source, pio_json, proto, out, overrides, cc, cxx, args.verbose)
        if args.report:
            result = extract(source, pio_json, proto, cc, cxx, args.verbose)
            args.report.write_text(json.dumps(result, indent=2, sort_keys=True) + "\n")
        if args.check:
            files2, _ = render_generation(source, pio_json, proto, out, overrides, cc, cxx, False)
            if files1 != files2:
                print("meshtastic_sync: nondeterministic generation", file=sys.stderr)
                return 1
            repo_root = out.parent.parent
            bad: list[str] = []
            for rel, content in sorted(files1.items()):
                p = repo_root / rel
                if not p.is_file():
                    bad.append(f"missing generated file: {rel}")
                elif p.read_text() != content:
                    bad.append(f"out of date: {rel}")
            bad.extend(check_stale_generated(repo_root, files1))
            if bad:
                for line in bad:
                    print("meshtastic_sync: " + line, file=sys.stderr)
                return 1
            print(f"meshtastic_sync: catalog up to date ({manifest1['summary']})")
            return 0
        write_generated(out.parent.parent, files1)
        print("meshtastic_sync: " + json.dumps(manifest1["summary"], sort_keys=True))
        return 0
    except SyncError as exc:
        print(f"meshtastic_sync: error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
