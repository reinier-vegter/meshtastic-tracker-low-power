#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/../.."

CC="${CC:-cc}"
CFLAGS="-std=c11 -Wall -Wextra -Werror -Isrc"
mkdir -p build/host

ran=0

if [ -f test/host/test_battery.c ]; then
    ran=$((ran + 1))
    echo "== battery"
    "$CC" $CFLAGS test/host/test_battery.c src/battery_math.c -o build/host/test_battery -lm
    ./build/host/test_battery
fi

if [ -f test/host/test_battery_profile.c ]; then
    ran=$((ran + 1))
    echo "== battery_profile"
    "$CC" -Itest/host/stubs $CFLAGS test/host/test_battery_profile.c \
        src/battery_profile.c src/battery_math.c \
        -o build/host/test_battery_profile -lm
    ./build/host/test_battery_profile
fi

if [ -f test/host/test_fem_power.c ]; then
    ran=$((ran + 1))
    echo "== fem_power"
    "$CC" $CFLAGS test/host/test_fem_power.c src/fem_power.c -o build/host/test_fem_power
    ./build/host/test_fem_power
fi

if [ -f test/host/test_schedule.c ]; then
    ran=$((ran + 1))
    echo "== schedule"
    "$CC" $CFLAGS test/host/test_schedule.c src/schedule.c -o build/host/test_schedule -lm
    ./build/host/test_schedule
fi

if [ -f test/host/test_config.c ]; then
    ran=$((ran + 1))
    echo "== config"
    "$CC" -Itest/host/stubs -Itest/host/config_fixture -Iboards/meshtastic $CFLAGS test/host/test_config.c \
        src/config.c src/board.c src/battery_profile.c src/battery_math.c -o build/host/test_config -lm
    ./build/host/test_config
fi

if [ -f test/host/test_config_override.c ]; then
    ran=$((ran + 1))
    echo "== config_override"
    "$CC" -Itest/host/stubs -Itest/host/config_override_fixture -Iboards/meshtastic $CFLAGS \
        test/host/test_config_override.c src/config.c src/board.c src/battery_profile.c src/battery_math.c \
        -o build/host/test_config_override -lm
    ./build/host/test_config_override
fi

if [ -f test/host/test_mesh_format.c ]; then
    ran=$((ran + 1))
    echo "== mesh_format"
    "$CC" $CFLAGS test/host/test_mesh_format.c src/mesh_format.c -o build/host/test_mesh_format
    ./build/host/test_mesh_format
fi

if [ -f test/host/test_gnss_parse.c ]; then
    ran=$((ran + 1))
    echo "== gnss_parse"
    "$CC" $CFLAGS -Icomponents/minmea test/host/test_gnss_parse.c src/gnss_parse.c \
        components/minmea/minmea.c components/minmea/minmea_timegm.c \
        -lm -o build/host/test_gnss_parse
    ./build/host/test_gnss_parse
fi

if [ -f test/host/test_mesh_frame.c ]; then
    ran=$((ran + 1))
    echo "== mesh_frame"
    "$CC" $CFLAGS test/host/test_mesh_frame.c src/mesh_frame.c src/mesh_format.c \
        -lcrypto -o build/host/test_mesh_frame
    ./build/host/test_mesh_frame
fi

if [ -f test/host/test_ota_window.c ]; then
    ran=$((ran + 1))
    echo "== ota_window"
    "$CC" $CFLAGS test/host/test_ota_window.c -o build/host/test_ota_window
    ./build/host/test_ota_window
fi

if [ -f test/host/test_board.c ]; then
    ran=$((ran + 1))
    echo "== board"
    "$CC" $CFLAGS -Iboards/meshtastic test/host/test_board.c src/board.c \
        -o build/host/test_board -lm
    ./build/host/test_board
fi

if [ -f test/host/test_board_index.c ] || [ -f test/host/test_board_custom.c ] || [ -f test/host/test_board_no_adc.c ]; then
    ran=$((ran + 1))
    echo "== board_selection_config"
    TB_INDEX=$(python3 -c 'import json; m=json.load(open("boards/meshtastic/manifest.json")); print(next(b["index"] for b in m["boards"] if b["id"]=="t_beam_1w"))')
    C3_INDEX=$(python3 -c 'import json; m=json.load(open("boards/meshtastic/manifest.json")); print(next(b["index"] for b in m["boards"] if b["id"]=="esp32c3_super_mini"))')
    "$CC" $CFLAGS -Iboards/meshtastic -DTRACKER_BOARD_INDEX="$C3_INDEX" \
        -DEXPECT_BOARD_ID='"esp32c3_super_mini"' \
        test/host/test_board_index.c src/board.c -o build/host/test_board_index
    ./build/host/test_board_index
    "$CC" -Itest/host/stubs -Itest/host/config_fixture -Iboards/meshtastic $CFLAGS \
        -DTRACKER_BOARD_INDEX="$TB_INDEX" test/host/test_board_custom.c \
        src/config.c src/board.c src/battery_profile.c src/battery_math.c \
        -o build/host/test_board_custom -lm
    ./build/host/test_board_custom
    "$CC" -Itest/host/stubs -Itest/host/config_fixture -Iboards/meshtastic $CFLAGS \
        -DTRACKER_BOARD_INDEX="$C3_INDEX" test/host/test_board_no_adc.c \
        src/config.c src/board.c src/battery_profile.c src/battery_math.c \
        -o build/host/test_board_no_adc -lm
    ./build/host/test_board_no_adc
fi

if [ -f test/host/test_meshtastic_sync.py ]; then
    ran=$((ran + 1))
    echo "== meshtastic_sync"
    python3 test/host/test_meshtastic_sync.py
fi

if [ -f test/host/test_mesh_payload.c ]; then
    ran=$((ran + 1))
    echo "== mesh_payload"
    "$CC" $CFLAGS -Icomponents/meshtastic_proto/include -Icomponents/nanopb \
        test/host/test_mesh_payload.c src/mesh_payload.c \
        components/nanopb/pb_common.c components/nanopb/pb_encode.c components/nanopb/pb_decode.c \
        -x c \
        components/meshtastic_proto/src/mesh.pb.cpp \
        components/meshtastic_proto/src/channel.pb.cpp \
        components/meshtastic_proto/src/config.pb.cpp \
        components/meshtastic_proto/src/device_ui.pb.cpp \
        components/meshtastic_proto/src/module_config.pb.cpp \
        components/meshtastic_proto/src/atak.pb.cpp \
        components/meshtastic_proto/src/portnums.pb.cpp \
        components/meshtastic_proto/src/telemetry.pb.cpp \
        components/meshtastic_proto/src/xmodem.pb.cpp \
        -o build/host/test_mesh_payload -lm
    ./build/host/test_mesh_payload
fi

if [ "$ran" -eq 0 ]; then
    echo "host tests: no test files yet"
else
    echo "host tests: $ran suite(s) passed"
fi
