idf_component_register(SRCS "thread_br.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_netif
                       PRIV_REQUIRES ieee802154 openthread esp_coex events)
