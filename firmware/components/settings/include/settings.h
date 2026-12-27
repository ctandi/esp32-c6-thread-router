// SPDX-License-Identifier: MPL-2.0
// Stored settings. Read them as a copy, change the copy, save it.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum { RADIO_BALANCED = 0, RADIO_PREFER_THREAD = 1, RADIO_AUTO = 2 } radio_mode_t;

#define SETTINGS_CA_MAX 4096

typedef struct {
    char name[33];
    char wifi_ssid[33];
    char wifi_pass[65];
    uint8_t board;
    bool external_antenna;
    uint8_t radio_mode;
    bool channel_auto;
    int8_t cca_threshold;
    bool mqtt_enabled;
    char mqtt_url[128];
    char mqtt_user[65];
    char mqtt_pass[65];
    bool mqtt_force_discovery;
    bool update_check;
    bool update_auto;
    bool update_beta;
    char update_url[160];
    char extra_host[64];
    bool force_setup;
} settings_t;

esp_err_t settings_init(void);
void settings_get(settings_t *out);
esp_err_t settings_save(const settings_t *in);

// The board is chosen at start, see board_choose(). stored and applied are -1 if never written.
// It is written separately because settings_save() only writes what changed.
void settings_get_board(int *stored, int *applied);
esp_err_t settings_set_board(uint8_t board, int applied);

// Raw blobs, used for password and token hashes and the MQTT certificate.
esp_err_t settings_get_blob(const char *key, void *buf, size_t *len);
esp_err_t settings_set_blob(const char *key, const void *buf, size_t len);
esp_err_t settings_erase_key(const char *key);

// Removes all settings and the Thread network, but keeps the board, which is a property of the
// hardware. The caller restarts the device.
esp_err_t settings_factory_reset(void);
