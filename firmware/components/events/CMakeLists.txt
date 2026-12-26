idf_component_register(SRCS "events.c" "event_ring.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_timer)
