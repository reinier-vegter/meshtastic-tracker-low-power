# Vendored components

- `nanopb/`: nanopb 0.4.9.3 (`pb.h`, `pb_common.c/.h`, `pb_encode.c/.h`, `pb_decode.c/.h`), zlib license (`nanopb/LICENSE.txt`). Source: https://github.com/nanopb/nanopb/releases/tag/nanopb-0.4.9.3
- `meshtastic_proto/`: generated nanopb files from Meshtastic firmware tag `v2.7.26.54e0d8d`, path `src/mesh/generated/meshtastic/` (files: mesh, channel, config, device_ui, module_config, atak, portnums, telemetry, xmodem). GPL-3.0 (`meshtastic_proto/LICENSE`); private use only unless distribution obligations are met.
- `minmea/`: minmea NMEA parser from https://github.com/kosma/minmea commit `c43c9e7c5ed788122a9d8a5445679e1594f8a030`, WTFPL.
- `RadioLib/`: RadioLib 8.0.0 (MIT, `license.txt`, upstream https://github.com/jgromes/RadioLib tag `8.0.0`) vendored with local patches that bound the two unbounded SX126x BUSY-pin loops to 1000 ms (`RADIOLIB_ERR_SPI_CMD_TIMEOUT`); see `RadioLib/PATCHES.md`. Upstream `src/` and `CMakeLists.txt` only.

Managed dependencies are declared in `src/idf_component.yml` (`espressif/ble_ota ~0.1.18`) and downloaded to `managed_components/`.
