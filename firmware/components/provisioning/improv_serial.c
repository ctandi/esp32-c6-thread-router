// SPDX-License-Identifier: MPL-2.0
#include "provisioning.h"

#include <stdio.h>
#include <string.h>
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_app_desc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "improv_frame.h"
#include "net_wifi.h"
#include "settings.h"

static const char *s_device_name;
static provisioning_done_cb_t s_on_done;

bool provisioning_apply_wifi(const char *ssid, const char *password)
{
    if (!net_wifi_try(ssid, password, 20000)) {
        return false;
    }
    settings_t s;
    settings_get(&s);
    strlcpy(s.wifi_ssid, ssid, sizeof(s.wifi_ssid));
    strlcpy(s.wifi_pass, password, sizeof(s.wifi_pass));
    s.force_setup = false;
    return settings_save(&s) == ESP_OK;
}

static void send(uint8_t type, const uint8_t *data, size_t length)
{
    static uint8_t frame[IMPROV_FRAME_MAX];
    size_t n = improv_encode(type, data, length, frame);
    usb_serial_jtag_write_bytes(frame, n, pdMS_TO_TICKS(200));
}

static void send_byte(uint8_t type, uint8_t value)
{
    send(type, &value, 1);
}

static void send_result(uint8_t command, const char *const *strings, size_t count)
{
    static uint8_t data[IMPROV_DATA_MAX];
    size_t n = improv_result(command, strings, count, data, sizeof(data));
    if (n) {
        send(IMPROV_RPC_RESULT, data, n);
    }
}

static void send_url(uint8_t command)
{
    wifi_info_t info;
    net_wifi_get_info(&info);
    char url[32];
    snprintf(url, sizeof(url), "http://%s/", info.ip);
    const char *strings[] = {url};
    send_result(command, strings, 1);
}

static void send_scan(void)
{
    static wifi_ap_t list[NET_WIFI_SCAN_MAX];
    int n = net_wifi_scan(list, NET_WIFI_SCAN_MAX);
    for (int i = 0; i < n; i++) {
        char rssi[8];
        snprintf(rssi, sizeof(rssi), "%d", list[i].rssi);
        const char *strings[] = {list[i].ssid, rssi, list[i].secure ? "YES" : "NO"};
        send_result(IMPROV_CMD_SCAN, strings, 3);
    }
    send_result(IMPROV_CMD_SCAN, NULL, 0);
}

static void handle(const improv_message_t *m)
{
    if (m->type != IMPROV_RPC || m->length < 2) {
        send_byte(IMPROV_ERROR_STATE, IMPROV_ERR_INVALID_RPC);
        return;
    }
    switch (m->data[0]) {
    case IMPROV_CMD_STATE:
        if (net_wifi_is_connected()) {
            send_byte(IMPROV_CURRENT_STATE, IMPROV_STATE_PROVISIONED);
            send_url(IMPROV_CMD_STATE);
        } else {
            send_byte(IMPROV_CURRENT_STATE, IMPROV_STATE_READY);
        }
        break;
    case IMPROV_CMD_INFO: {
        const char *strings[] = {"ESP Thread Router", esp_app_get_description()->version, "ESP32-C6", s_device_name};
        send_result(IMPROV_CMD_INFO, strings, 4);
        break;
    }
    case IMPROV_CMD_SCAN:
        send_scan();
        break;
    case IMPROV_CMD_WIFI: {
        char ssid[33], password[65];
        if (!improv_parse_wifi(m->data, m->length, ssid, sizeof(ssid), password, sizeof(password))) {
            send_byte(IMPROV_ERROR_STATE, IMPROV_ERR_INVALID_RPC);
            break;
        }
        send_byte(IMPROV_ERROR_STATE, IMPROV_ERR_NONE);
        send_byte(IMPROV_CURRENT_STATE, IMPROV_STATE_PROVISIONING);
        bool ok = provisioning_apply_wifi(ssid, password);
        memset(password, 0, sizeof(password));
        if (ok) {
            send_byte(IMPROV_CURRENT_STATE, IMPROV_STATE_PROVISIONED);
            send_url(IMPROV_CMD_WIFI);
            if (s_on_done) {
                s_on_done();
            }
        } else {
            send_byte(IMPROV_ERROR_STATE, IMPROV_ERR_CONNECT);
            send_byte(IMPROV_CURRENT_STATE, IMPROV_STATE_READY);
        }
        break;
    }
    default:
        send_byte(IMPROV_ERROR_STATE, IMPROV_ERR_UNKNOWN_RPC);
    }
}

static void improv_task(void *arg)
{
    static improv_parser_t parser;
    uint8_t byte;
    for (;;) {
        if (usb_serial_jtag_read_bytes(&byte, 1, portMAX_DELAY) != 1) {
            continue;
        }
        improv_message_t message;
        bool bad_checksum;
        if (improv_parse(&parser, byte, &message, &bad_checksum)) {
            handle(&message);
        } else if (bad_checksum) {
            send_byte(IMPROV_ERROR_STATE, IMPROV_ERR_INVALID_RPC);
        }
    }
}

void provisioning_start_improv(const char *device_name, provisioning_done_cb_t on_done)
{
    s_device_name = device_name;
    s_on_done = on_done;
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.rx_buffer_size = 512;
    config.tx_buffer_size = 1024;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&config));
    usb_serial_jtag_vfs_use_driver();
    xTaskCreate(improv_task, "improv", 4096, NULL, 4, NULL);
}
