// SPDX-License-Identifier: MPL-2.0
// Publishes the values over MQTT, with Home Assistant discovery.
#pragma once

#include <stdbool.h>

// integration_set_up says whether our own Home Assistant integration has a
// token; discovery is then not sent, so nothing appears twice.
void mqtt_bridge_init(const char *device_id, bool (*integration_set_up)(void));
// Reconnects with the current settings.
void mqtt_bridge_apply(void);
bool mqtt_bridge_connected(void);
