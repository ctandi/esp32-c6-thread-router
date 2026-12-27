// SPDX-License-Identifier: MPL-2.0
// Turns counters into rates, history and a health rating. Plain C, tested on a PC.
// All percentages are in hundredths: 250 means 2.5 %.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIAG_SAMPLE_S 10
#define DIAG_WINDOW_SAMPLES 31  // five minutes
#define DIAG_HISTORY_HOURS 24
// Below this many transmissions in five minutes the rating does not judge the loss figures. A
// router without devices sends about 25, where a few cut-off ones would flip the rating.
#define DIAG_MIN_ATTEMPTS 50

// Totals since start. They may wrap around.
typedef struct {
    uint32_t unicast;      // messages that expect an answer
    uint32_t attempts;     // all transmissions including repeats
    uint32_t lost;         // given up after all repeats
    uint32_t retries;
    uint32_t interrupted;  // cut off by our own Wi-Fi
    uint32_t no_access;    // channel not available (includes interrupted)
    uint32_t received;
    uint32_t damaged;
} diag_sample_t;

typedef struct {
    uint32_t attempts;  // transmissions in the period
    uint16_t lost;
    uint16_t retries;
    uint16_t interrupted;
    uint16_t busy;
    uint16_t damaged;
} diag_rates_t;

typedef struct {
    diag_sample_t samples[DIAG_WINDOW_SAMPLES];
    uint32_t count;
} diag_window_t;

typedef struct {
    diag_sample_t hour_start;
    uint32_t samples;
    diag_rates_t hours[DIAG_HISTORY_HOURS];
    uint32_t total_hours;
    bool started;
} diag_history_t;

// The signal counts as weak below the first limit and as fine again above the second.
#define DIAG_RSSI_WEAK (-75)
#define DIAG_RSSI_FINE (-72)

typedef struct {
    int32_t average;  // in 1/16 dBm
    bool known;
    bool weak;
} diag_signal_t;

typedef enum { HEALTH_GOOD, HEALTH_FAIR, HEALTH_POOR } health_level_t;

typedef struct {
    bool thread_on;       // a network is stored and Thread is enabled
    bool thread_joined;   // part of the network
    bool has_network;
    bool wifi_connected;
    bool wifi_weak;
    diag_rates_t rates;
    uint32_t free_memory;
} health_input_t;

void diag_rates_between(const diag_sample_t *from, const diag_sample_t *to, diag_rates_t *out);
void diag_window_add(diag_window_t *window, const diag_sample_t *sample);
void diag_window_rates(const diag_window_t *window, diag_rates_t *out);
// Call once per sample period.
void diag_history_add(diag_history_t *history, const diag_sample_t *sample);
// Oldest first. Returns how many hours are filled.
size_t diag_history_get(const diag_history_t *history, diag_rates_t *out, size_t max);
// Call once per sample period. One reading of the signal strength jumps by several dB, so this
// looks at the average of about the last minute.
bool diag_signal_weak(diag_signal_t *signal, bool connected, int rssi);
health_level_t diag_health(const health_input_t *in, const char **reason);
const char *diag_health_name(health_level_t level);
