// SPDX-License-Identifier: MPL-2.0
// Firmware updates: check, slow download, upload, and the self-test that
// undoes a bad update. Every new firmware must carry the right signature.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "update_logic.h"

typedef enum { UPDATE_IDLE, UPDATE_CHECKING, UPDATE_DOWNLOADING, UPDATE_RESTARTING, UPDATE_FAILED } update_state_t;

typedef struct {
    update_state_t state;
    int progress;  // percent while downloading
    bool checked;
    bool available;
    bool testing;  // a new firmware is running its self-test
    char current[32];
    char latest[32];
    char notes[300];
    char error[96];
    uint32_t last_check_s;  // uptime
} update_status_t;

// web_ok says whether the web server answers; used by the self-test.
void updater_init(bool (*web_ok)(void));
void updater_get_status(update_status_t *out);
esp_err_t updater_check(void);    // in the background
esp_err_t updater_install(void);  // in the background, restarts when done

// Firmware sent by the browser.
esp_err_t updater_upload_begin(size_t size);
esp_err_t updater_upload_write(const void *data, size_t length);
// Verifies the signature and selects the new firmware. The caller restarts.
esp_err_t updater_upload_finish(void);
void updater_upload_abort(void);
