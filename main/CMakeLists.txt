idf_component_register(SRCS "tusb_midi_main.c"
                    INCLUDE_DIRS "."
                    PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_driver_uart esp_lcd
                    )
