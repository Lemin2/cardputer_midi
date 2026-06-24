idf_component_register(
    SRCS
        "app_main.cpp"
        "cardputer_bsp.cpp"
        "midi_engine.cpp"
        "midi_ui.cpp"
        "usb_midi_device.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_driver_uart esp_lcd
)
