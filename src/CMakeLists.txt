set(TRACKER_IDF_REQUIRES
    esp_app_format
    esp_driver_gpio
    esp_driver_uart
    esp_adc
    esp_timer
    esp_hw_support
    nvs_flash
    mbedtls
    bt
    app_update
    RadioLib
    ble_ota
    nanopb
    meshtastic_proto
    minmea
)
if(CONFIG_IDF_TARGET MATCHES "esp32s3|esp32c3|esp32c6")
    list(APPEND TRACKER_IDF_REQUIRES esp_driver_usb_serial_jtag)
endif()

idf_component_register(
    SRCS
        "main.c"
        "board.c"
        "board_power.c"
        "config.c"
        "state.c"
        "battery.c"
        "battery_math.c"
        "battery_profile.c"
        "schedule.c"
        "gnss.c"
        "gnss_parse.c"
        "radio.cpp"
        "fem_power.c"
        "mesh_format.c"
        "mesh_payload.c"
        "mesh_frame.c"
        "mesh_tx.c"
        "ota.c"
    INCLUDE_DIRS "." "../config" "../boards/meshtastic"
    REQUIRES ${TRACKER_IDF_REQUIRES}
)
if(DEFINED TRACKER_BOARD_INDEX)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TRACKER_BOARD_INDEX=${TRACKER_BOARD_INDEX})
endif()
