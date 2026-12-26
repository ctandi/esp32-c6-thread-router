idf_component_register(SRCS "diagnostics.c" "diag_logic.c"
                       INCLUDE_DIRS "include"
                       REQUIRES net_wifi thread_br util
                       PRIV_REQUIRES esp_driver_tsens esp_timer events radio_tuner settings)
