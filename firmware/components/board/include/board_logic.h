// SPDX-License-Identifier: MPL-2.0
// Button and LED rules. No hardware calls, so they are tested on a PC.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BUTTON_SETUP_MS 5000
#define BUTTON_FACTORY_MS 12000

typedef enum { BUTTON_NONE, BUTTON_SETUP, BUTTON_FACTORY } button_action_t;

typedef enum { LED_CONNECTING, LED_SETUP, LED_RUNNING, LED_UPDATING } led_state_t;

// What releasing the button after held_ms does.
button_action_t button_action(uint32_t held_ms);

// Whether the LED is on, time_ms after start. held_ms is non-zero while the button is down.
bool led_on(led_state_t state, uint32_t time_ms, uint32_t held_ms);
