idf_component_register(SRCS "app_main.c"
                       PRIV_REQUIRES nvs_flash esp_netif esp_event esp_timer esp_hw_support vfs mdns
                                     esp_app_format board settings events net_wifi provisioning thread_br)
