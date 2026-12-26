idf_component_register(SRCS "app_main.c"
                       PRIV_REQUIRES hal soc esp_netif esp_event esp_timer esp_hw_support vfs mdns esp_app_format board
                                     settings events net_wifi provisioning thread_br radio_tuner diagnostics
                                     http_server otbr_rest mqtt_bridge updater)
