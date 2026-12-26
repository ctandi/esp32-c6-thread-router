// SPDX-License-Identifier: MPL-2.0
// Wi-Fi connection of the router.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_netif.h"

#define NET_WIFI_SCAN_MAX 20

typedef struct {
    bool connected;
    int8_t rssi;
    uint8_t channel;
    uint32_t reconnects;
    char ip[16];
} wifi_info_t;

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool secure;
} wifi_ap_t;

// Called once, the first time the router has an address.
typedef void (*net_wifi_ready_cb_t)(void);

void net_wifi_init(const char *hostname);
void net_wifi_start(const char *ssid, const char *password, net_wifi_ready_cb_t on_ready);
void net_wifi_start_ap(const char *ap_ssid);  // setup hotspot, never while Thread runs
void net_wifi_stop_ap(void);
bool net_wifi_is_connected(void);
esp_netif_t *net_wifi_sta_netif(void);
void net_wifi_get_info(wifi_info_t *out);

// Tries new credentials. On failure the old ones are used again.
bool net_wifi_try(const char *ssid, const char *password, uint32_t timeout_ms);
// Returns the number of networks found, strongest first.
int net_wifi_scan(wifi_ap_t *out, int max);
// Pings the home router once; the answer is used by net_wifi_gateway_ok().
void net_wifi_check_gateway(void);
// False after two unanswered checks in a row.
bool net_wifi_gateway_ok(void);
// Disconnects and stays away for some time, for tests.
void net_wifi_pause(uint32_t seconds);
