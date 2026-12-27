# RadioLib 8.0.0 — local patches

Vendored from `https://github.com/jgromes/RadioLib` tag `8.0.0` (MIT, `license.txt`), `src/` and
`CMakeLists.txt` only. Local changes (also marked `local patch` in the code):

1. `src/modules/SX126x/SX126x.h` — add `RADIOLIB_SX126X_BUSY_TIMEOUT_MS` (default 1000 ms).
2. `src/modules/SX126x/SX126x_config.cpp` — bound the BUSY-pin wait after calibration; returns
   `RADIOLIB_ERR_SPI_CMD_TIMEOUT` after the timeout.
3. `src/modules/SX126x/SX126x.cpp` (`launchMode`, TX path) — bound the BUSY-pin wait after
   `setTx()`; returns `RADIOLIB_ERR_SPI_CMD_TIMEOUT` after the timeout (propagates to `transmit()`
   and `radio_init()`/`radio_tx()` as an error instead of hanging the wake cycle).

Upgrade procedure: re-vendor upstream 8.0.0 (`src/`, `CMakeLists.txt`, `license.txt`), reapply the
three hunks, rerun the build and host tests.
