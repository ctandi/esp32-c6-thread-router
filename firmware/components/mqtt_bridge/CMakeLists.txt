idf_component_register(SRCS "mqtt_bridge.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES mqtt mbedtls esp_app_format esp_timer diagnostics events util settings updater)
