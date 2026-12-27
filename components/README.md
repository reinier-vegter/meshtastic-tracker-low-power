# Vendored components

- `nanopb/`: nanopb 0.4.9.3 (`pb.h`, `pb_common.c/.h`, `pb_encode.c/.h`, `pb_decode.c/.h`), zlib license (`nanopb/LICENSE.txt`). Source: https://github.com/nanopb/nanopb/releases/tag/nanopb-0.4.9.3
- `meshtastic_proto/`: generated nanopb files from Meshtastic firmware tag `v2.7.26.54e0d8d`, path `src/mesh/generated/meshtastic/` (files: mesh, channel, config, device_ui, module_config, atak, portnums, telemetry, xmodem). GPL-3.0 (`meshtastic_proto/LICENSE`); private use only unless distribution obligations are met.
- `minmea/`: minmea NMEA parser from https://github.com/kosma/minmea commit `c43c9e7c5ed788122a9d8a5445679e1594f8a030`, WTFPL.
- `ble_ota/`: `espressif/ble_ota` 0.1.18 (Apache-2.0, `license.txt`, upstream https://github.com/espressif/esp-iot-solution commit `e1a8f5c3e07d17218fbefeec996520536e2d282d`, `components/bluetooth/ble_profiles/esp/ble_ota`). Vendored with local authenticated-pairing patches documented in `ble_ota/PATCHES.md`; all other files are upstream.
- `RadioLib/`: RadioLib 8.0.0 (MIT, `license.txt`, upstream https://github.com/jgromes/RadioLib tag `8.0.0`) vendored with local patches that bound the two unbounded SX126x BUSY-pin loops to 1000 ms (`RADIOLIB_ERR_SPI_CMD_TIMEOUT`); see `RadioLib/PATCHES.md`. Upstream `src/` and `CMakeLists.txt` only.

`ble_ota` was previously a managed dependency; it is vendored because its GATT table and SMP setup require local security patches. `src/idf_component.yml` declares only the IDF version; component-manager transitive dependencies resolve into `managed_components/` (gitignored).
