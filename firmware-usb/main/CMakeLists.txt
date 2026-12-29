idf_component_register(SRCS "radio_main.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES openthread board nvs_flash vfs esp_event esp_timer)

# Lets the light show whether Home Assistant is talking to the radio.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=otPlatUartReceived")
