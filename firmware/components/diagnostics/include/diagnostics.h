// SPDX-License-Identifier: MPL-2.0
// Collects what the router knows about itself every ten seconds. The web page,
// API, MQTT and the Home Assistant integration all read this one snapshot.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "diag_logic.h"
#include "entities_gen.h"
#include "json_writer.h"
#include "net_wifi.h"
#include "thread_br.h"

#define ENTITY_AS_ENUM(id, ...) ENTITY_##id,
typedef enum { ENTITY_LIST(ENTITY_AS_ENUM) ENTITY_COUNT } entity_id_t;
#undef ENTITY_AS_ENUM

typedef struct {
    uint32_t uptime_s;
    uint32_t free_memory;
    uint32_t lowest_free_memory;
    int temperature_tenths;
    bool has_temperature;
    wifi_info_t wifi;
    bool wifi_weak;  // averaged, see diag_signal_weak
    tbr_state_t thread;
    tbr_counters_t counters;
    uint32_t devices;
    uint32_t interrupted;
    diag_rates_t rates;  // last five minutes
    health_level_t health;
    const char *health_reason;
    uint8_t radio_mode;
    bool prefer_thread;
} diag_snapshot_t;

void diag_init(void);
void diag_get(diag_snapshot_t *out);
// Hourly figures, oldest first.
size_t diag_get_history(diag_rates_t *out, size_t max);
const char *diag_restart_reason(void);
// Writes one value, with the key as name (or NULL inside arrays).
void diag_write_value(jw_t *w, const char *key, entity_id_t id, const diag_snapshot_t *s);
// Writes "values": {...} with every entry of shared/entities.yaml.
void diag_write_values(jw_t *w, const diag_snapshot_t *s);
