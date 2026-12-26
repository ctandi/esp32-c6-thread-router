// SPDX-License-Identifier: MPL-2.0
// How to reconnect after losing Wi-Fi. Plain C, tested on a PC.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BACKOFF_QUICK_TRIES 3
#define BACKOFF_MAX_S 300

typedef struct {
    uint32_t delay_s;       // wait before the next attempt
    bool known_channel;     // only try the channel used last
} backoff_step_t;

// attempt counts from 1. Quick tries on the known channel come first, then
// searches over all channels with growing pauses.
backoff_step_t backoff_step(uint32_t attempt);
