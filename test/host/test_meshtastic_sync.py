#!/usr/bin/env python3
"""Synthetic fail-closed checks for the embedded Meshtastic board import."""

import importlib.util
import json
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SYNC_PATH = REPO / "tools/meshtastic_sync/sync_boards.py"
PROTO = REPO / "components/meshtastic_proto/include/meshtastic/mesh.pb.h"


def load_sync():
    spec = importlib.util.spec_from_file_location("sync_boards", SYNC_PATH)
    mod = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(mod)
    return mod


def write(path: Path, text: str):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)


def make_fixture(root: Path):
    upstream = root / "upstream"
    write(upstream / "src/platform/esp32/architecture.h",
          "#pragma once\n"
          "#ifndef HW_VENDOR\n#define HW_VENDOR meshtastic_HardwareModel_PRIVATE_HW\n#endif\n"
          "#define LORA_SCK 5\n#define LORA_MISO 19\n#define LORA_MOSI 27\n#define LORA_CS 18\n"
          "#define GPS_BAUDRATE 9600\n")
    write(upstream / "src/RF95Configuration.h", "#pragma once\n")

    # Conditional pin selection with -Ivariants/... (no space) and -DCROW_SELECT.
    write(upstream / "variants/esp32/test/variant.h",
          "#pragma once\n"
          "#define USE_SX1262\n"
          "#define SX126X_CS LORA_CS\n#define SX126X_DIO1 LORA_DIO1\n"
          "#define SX126X_RESET LORA_RESET\n#define SX126X_BUSY 32\n"
          "#define SX126X_DIO2_AS_RF_SWITCH\n#define SX126X_DIO3_TCXO_VOLTAGE 1.8\n"
          "#define BATTERY_PIN 35\n#define ADC_CHANNEL ADC1_GPIO35_CHANNEL\n"
          "#define ADC_MULTIPLIER 2.0\n"
          "#if CROW_SELECT == 1\n#define GPS_RX_PIN 18\n#define GPS_TX_PIN 17\n"
          "#else\n#define GPS_RX_PIN 19\n#define GPS_TX_PIN 20\n#endif\n")
    write(upstream / "variants/esp32c3/alias/pins_arduino.h",
          "static const uint8_t RX1 = 21;\nstatic const uint8_t TX1 = 20;\n")
    write(upstream / "variants/esp32c3/alias/variant.h",
          "#pragma once\n"
          "#define USE_LLCC68\n#define TCXO_OPTIONAL\n"
          "#define SX126X_CS LORA_CS\n#define SX126X_DIO1 3\n"
          "#define SX126X_BUSY 4\n#define SX126X_RESET 5\n"
          "#define SX126X_DIO3_TCXO_VOLTAGE 1.8\n"
          "#define GPS_RX_PIN RX1\n#define GPS_TX_PIN TX1\n"
          "#define BATTERY_PIN -1\n")

    # PMU and gauge/hook boards must be quarantined, not silently generated.
    write(upstream / "variants/esp32s3/pmu/variant.h",
          "#pragma once\n#define USE_SX1262\n#define HAS_PMU\n#define HAS_AXP2101\n"
          "#define SX126X_CS 8\n#define SX126X_DIO1 14\n#define SX126X_BUSY 13\n"
          "#define SX126X_RESET 12\n#define GPS_RX_PIN 39\n#define GPS_TX_PIN 38\n")
    write(upstream / "variants/esp32s3/hook/variant.h",
          "#pragma once\n#define USE_SX1262\n#define HAS_BQ27220\n"
          "#define SX126X_CS 8\n#define SX126X_DIO1 14\n#define SX126X_BUSY 13\n"
          "#define SX126X_RESET 12\n#define GPS_RX_PIN 39\n#define GPS_TX_PIN 38\n")
    write(upstream / "variants/esp32s3/hook/variant.cpp",
          "void earlyInitVariant() {}\n")
    write(upstream / "variants/esp32/unresolved/variant.h",
          "#pragma once\n#define USE_SX1262\n#define SX126X_CS 8\n#define SX126X_DIO1 14\n"
          "#define SX126X_BUSY 13\n#define SX126X_RESET 12\n"
          "#define GPS_RX_PIN NOT_RESOLVABLE_PIN\n#define GPS_TX_PIN 17\n")

    def env(name, arch, flags, hw="110", board="esp32doit-devkit-v1", hw_model="110"):
        section = [
            ["custom_meshtastic_architecture", arch],
            ["custom_meshtastic_hw_model", hw_model],
            ["custom_meshtastic_hw_model_slug", hw],
            ["custom_meshtastic_display_name", name],
            ["board", board],
            ["build_flags", flags],
            ["board_upload.flash_size", "4MB"],
        ]
        return ["env:" + name, section]

    sections = [
        env("conditional", "esp32",
            ["-Ivariants/esp32/test", "-DCROW_SELECT=1", "-DUSE_SX1262",
             "-DLORA_DIO1=33", "-DLORA_RESET=23"]),
        env("alias", "esp32-c3",
            ["-I", "variants/esp32c3/alias"], board="esp32-c3-devkitm-1"),
        env("pmu", "esp32-s3",
            ["-Ivariants/esp32s3/pmu", "-DUSE_SX1262"], board="esp32-s3-devkitc-1"),
        env("hook", "esp32-s3",
            ["-Ivariants/esp32s3/hook", "-DUSE_SX1262"], board="esp32-s3-devkitc-1"),
        env("unresolved", "esp32",
            ["-Ivariants/esp32/unresolved", "-DUSE_SX1262"], board="esp32doit-devkit-v1"),
    ]
    pio_json = root / "pio.json"
    pio_json.write_text(json.dumps(sections))
    return upstream, pio_json


def main():
    mod = load_sync()
    assert mod.canonical_id_for_env("heltec-v4", {}) == "heltec_v4"
    assert mod.parse_atten_db("ADC_ATTEN_DB_2_5") == 2.5
    assert mod.map_battery_adc("esp32", 35, None, 0) == (0, 7)
    assert mod.map_battery_adc("esp32", 13, "ADC2_GPIO13_CHANNEL", 0) == (1, 4)
    assert mod.map_battery_adc("esp32s3", 1, "ADC1_GPIO1_CHANNEL", 0) == (0, 0)
    assert mod.map_battery_adc("esp32c3", 20, None, 0) is None
    assert mod.freq_token("80000000L") == "80M"
    assert mod.freq_token("40000000L") == "40M"

    with tempfile.TemporaryDirectory(prefix="mst-sync-test-") as td:
        root = Path(td)
        upstream, pio = make_fixture(root)
        result = mod.extract(upstream, pio, PROTO, "cc", "g++")
        assert not result["errors"], result["errors"]
        assert len(result["candidates"]) == 5
        hw_enum = mod.parse_hw_enum(PROTO)
        by_env = {c["env"]: c for c in result["candidates"]}

        cond = by_env["conditional"]
        assert cond["gps_rx_raw"] == "18" and cond["gps_tx_raw"] == "17"
        a = mod.analyze_candidate(cond, "conditional", upstream, {}, hw_enum)
        assert a["status"] == "supported", a["blockers"]
        assert a["verification"] == "unverified"
        a = mod.analyze_candidate(
            cond, "conditional", upstream,
            {"boards": {"conditional": {"verification": "compile-tested"}}}, hw_enum)
        assert a["verification"] == "compile-tested"
        try:
            mod.analyze_candidate(
                cond, "conditional", upstream,
                {"boards": {"conditional": {"verification": "bogus"}}}, hw_enum)
            raise AssertionError("invalid verification tier accepted")
        except mod.SyncError:
            pass
        a = mod.analyze_candidate(cond, "conditional", upstream, {}, hw_enum)
        assert a["fields"]["gnss"]["rx"] == 18
        assert a["fields"]["battery"]["gpio"] == 35
        assert a["fields"]["battery"]["adc_channel"] == 7
        assert a["fields"]["battery"]["adc_unit"] == 0

        alias = by_env["alias"]
        assert alias["values"]["GPS_RX_PIN"] == 21 and alias["values"]["GPS_TX_PIN"] == 20
        a = mod.analyze_candidate(alias, "alias", upstream, {}, hw_enum)
        assert a["status"] == "supported", a["blockers"]
        assert a["fields"]["radios"][0]["type"] == "llcc68"
        assert a["fields"]["radios"][0]["tcxo_optional"] is True
        assert a["fields"]["battery"]["kind"] == "none"
        assert a["fields"]["soc"] == "esp32c3"

        a = mod.analyze_candidate(by_env["pmu"], "pmu", upstream, {}, hw_enum)
        assert a["status"] == "catalog-only"
        assert "unsupported_power_has_axp2101" in a["blockers"]
        assert "unsupported_power_has_pmu" in a["blockers"]

        a = mod.analyze_candidate(by_env["hook"], "hook", upstream, {}, hw_enum)
        assert a["status"] == "catalog-only"
        assert "unsupported_power_has_bq27220" in a["blockers"]
        assert "variant_cpp_hook" in a["blockers"]

        a = mod.analyze_candidate(by_env["unresolved"], "unresolved", upstream, {}, hw_enum)
        assert a["status"] == "catalog-only"
        assert any(x.startswith("unresolved_symbols:") for x in a["blockers"])

    print("meshtastic_sync: all checks passed")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as exc:
        print(f"FAIL meshtastic_sync: {exc}", file=sys.stderr)
        sys.exit(1)
