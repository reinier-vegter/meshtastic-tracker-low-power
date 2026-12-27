idf_component_register(
    SRCS
        "src/mesh.pb.cpp"
        "src/channel.pb.cpp"
        "src/config.pb.cpp"
        "src/device_ui.pb.cpp"
        "src/module_config.pb.cpp"
        "src/atak.pb.cpp"
        "src/portnums.pb.cpp"
        "src/telemetry.pb.cpp"
        "src/xmodem.pb.cpp"
    INCLUDE_DIRS "include"
    REQUIRES nanopb
)
