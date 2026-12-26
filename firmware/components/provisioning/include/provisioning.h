// SPDX-License-Identifier: MPL-2.0
// First-time Wi-Fi setup: Improv over the USB cable and, without Wi-Fi, a hotspot.
#pragma once

#include <stdbool.h>

// Called after new Wi-Fi details were tested and saved.
typedef void (*provisioning_done_cb_t)(void);

// Listens on the USB port for the web installer.
void provisioning_start_improv(const char *device_name, provisioning_done_cb_t on_done);

// Tests the credentials and saves them if they work. Returns false if they do not.
bool provisioning_apply_wifi(const char *ssid, const char *password);
