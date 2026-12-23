idf_component_register(SRCS "launcher.cpp" "font.cpp"
    INCLUDE_DIRS "." "../common"
    REQUIRES driver esp_driver_gpio esp_driver_spi esp_timer esp_psram
             fatfs sdmmc app_update bootloader_support seeed_epaper)
