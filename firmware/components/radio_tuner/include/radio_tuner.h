// SPDX-License-Identifier: MPL-2.0
// Shares the one radio between Wi-Fi and Thread: modes, the automatic mode, the
// comparison test, the channel advisor and the count of interruptions.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "radio_logic.h"

typedef struct {
    bool running;
    bool finished;
    bool aborted;
    uint16_t device;  // short address that is pinged
    uint32_t elapsed_s;
    uint32_t total_s;
    radio_test_side_t balanced;
    radio_test_side_t prefer_thread;
    radio_verdict_t verdict;
} radio_test_t;

typedef struct {
    int8_t rssi[16];  // channel 11 first, -128 not measured
    bool overlaps_wifi[16];
    uint8_t suggested;
    uint8_t current;
} channel_scan_t;

// radio_on is false during Wi-Fi setup, when Thread and its radio are off.
void radio_tuner_init(bool radio_on);
// Applies the mode and threshold from the settings.
void radio_tuner_apply(void);
// Transmissions cut off because Wi-Fi needed the radio, since start.
uint32_t radio_tuner_interrupted(void);
// Every time the driver reported that Wi-Fi took the radio, also while replying.
uint32_t radio_tuner_breaks(void);
bool radio_tuner_prefers_thread(void);
// Call every few seconds with totals for the automatic mode.
void radio_tuner_tick(uint32_t now_s, bool wifi_ok, uint32_t attempts, uint32_t interrupted, uint32_t unicast,
                      uint32_t lost);

// Pings a mains powered device in both modes, about 20 minutes.
esp_err_t radio_test_start(uint16_t rloc16);
void radio_test_stop(void);
void radio_test_get(radio_test_t *out);

// Takes about six seconds, during which the Wi-Fi connection can drop for a moment.
esp_err_t radio_channel_scan(int wifi_channel, channel_scan_t *out);

// The same in the background, for the web page: a dropped connection must not lose the result.
typedef enum { RADIO_SCAN_NONE, RADIO_SCAN_RUNNING, RADIO_SCAN_DONE, RADIO_SCAN_FAILED } radio_scan_state_t;
esp_err_t radio_scan_start(int wifi_channel);
radio_scan_state_t radio_scan_get(channel_scan_t *out);
