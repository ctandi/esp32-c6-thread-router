idf_component_register(SRCS "improv_serial.c" "improv_frame.c" "captive_dns.c" "dns_answer.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES esp_driver_usb_serial_jtag esp_app_format lwip net_wifi settings)
