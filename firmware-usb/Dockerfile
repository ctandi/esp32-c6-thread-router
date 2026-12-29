# Espressif's image with the two USB fixes the radio firmware needs, see patches/.
# The build stops here if a patch no longer fits.
FROM espressif/idf:v5.5.7
COPY patches /patches
RUN set -e; cd /opt/esp/idf; \
    for patch in /patches/*.patch; do git apply --verbose "$patch"; done; \
    grep -q usb_serial_jtag_ll_get_frame_num components/esp_driver_usb_serial_jtag/src/usb_serial_jtag_connection_monitor.c; \
    grep -q "usb_serial_jtag_write_bytes(buf, buf_length" components/openthread/src/port/esp_openthread_uart.c
