idf_component_register(SRCS "radio_tuner.c" "radio_logic.c" "coex_count.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES ieee802154 esp_coex esp_timer events net_wifi settings thread_br)

# Count what Wi-Fi cuts off (coex_count.c).
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=ieee802154_inner_transmit_failed"
    "-u __wrap_ieee802154_inner_transmit_failed"
    "-Wl,--wrap=esp_coex_ieee802154_coex_break_notify"
    "-u __wrap_esp_coex_ieee802154_coex_break_notify")
