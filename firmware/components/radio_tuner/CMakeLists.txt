idf_component_register(SRCS "radio_tuner.c" "radio_logic.c" "coex_count.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES ieee802154 esp_coex esp_timer events net_wifi settings thread_br)

# Count how often Wi-Fi cuts off a Thread transmission (coex_count.c).
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=esp_coex_ieee802154_coex_break_notify"
    "-u __wrap_esp_coex_ieee802154_coex_break_notify")
