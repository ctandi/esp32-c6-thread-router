idf_component_register(SRCS "net_wifi.c" "backoff.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_netif
                       PRIV_REQUIRES esp_wifi esp_event esp_timer lwip events)
