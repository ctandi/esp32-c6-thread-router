// SPDX-License-Identifier: MPL-2.0
// The rules of the automatic radio mode and the channel advisor.
// Plain C, tested on a PC. Percentages are in hundredths.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define RADIO_DECIDE_EVERY_S (15 * 60)
#define RADIO_MIN_ATTEMPTS 200
#define RADIO_BLOCK_S (6 * 60 * 60)
#define RADIO_QUIET_PERIODS 4

typedef enum { RADIO_KEEP, RADIO_GO_THREAD, RADIO_GO_BALANCED } radio_action_t;

typedef struct {
    bool prefer_thread;  // what automatic currently uses
    uint8_t quiet;
    uint32_t blocked_until_s;
    uint32_t next_decision_s;
} radio_auto_t;

typedef struct {
    uint32_t now_s;
    bool wifi_ok;  // connected and the home router answers
    // Measured since the last decision:
    uint32_t attempts;
    uint16_t interrupted;
    uint16_t lost;
} radio_auto_input_t;

void radio_auto_init(radio_auto_t *state, uint32_t now_s);
// Call often. Returns a change to make and, then, why in *reason.
// *period_over tells the caller to start measuring the next period.
radio_action_t radio_auto_step(radio_auto_t *state, const radio_auto_input_t *in, const char **reason,
                               bool *period_over);

typedef struct {
    uint32_t sent;
    uint32_t received;
    uint32_t total_ms;  // round trip times of the received ones added up
} radio_test_side_t;

typedef enum { RADIO_TEST_NO_DIFFERENCE, RADIO_TEST_BALANCED_BETTER, RADIO_TEST_THREAD_BETTER } radio_verdict_t;

// Compares the losses of the two modes. Only calls one better if the difference
// is at least 1 % and larger than chance explains.
radio_verdict_t radio_test_verdict(const radio_test_side_t *balanced, const radio_test_side_t *prefer_thread);

// Whether a Wi-Fi channel (1..14) covers a Thread channel (11..26).
bool radio_overlaps_wifi(int wifi_channel, int thread_channel);
// Picks a quiet Thread channel. rssi[0] is channel 11, -128 means not measured.
// wifi_channel may be 0 if unknown.
int radio_best_channel(const int8_t rssi[16], int wifi_channel);
// Channel for a new network without a measurement: one of 25, 20 and 15, clear of the Wi-Fi channel.
int radio_default_channel(int wifi_channel);
