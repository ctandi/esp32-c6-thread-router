idf_component_register(SRCS "board.c" "board_logic.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_driver_gpio
                       PRIV_REQUIRES esp_driver_rmt esp_timer spi_flash)
