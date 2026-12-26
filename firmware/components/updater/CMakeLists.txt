idf_component_register(SRCS "updater.c" "update_logic.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES app_update esp_app_format esp_https_ota esp_http_client mbedtls esp_partition
                                     esp_timer json util settings events net_wifi thread_br)
