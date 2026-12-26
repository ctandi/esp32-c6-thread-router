// SPDX-License-Identifier: MPL-2.0
#include "board_logic.h"

button_action_t button_action(uint32_t held_ms)
{
    if (held_ms >= BUTTON_FACTORY_MS) {
        return BUTTON_FACTORY;
    }
    if (held_ms >= BUTTON_SETUP_MS) {
        return BUTTON_SETUP;
    }
    return BUTTON_NONE;
}

bool led_on(led_state_t state, uint32_t time_ms, uint32_t held_ms)
{
    // The button overrides the normal pattern so the user knows when to let go.
    if (held_ms >= BUTTON_FACTORY_MS) {
        return true;
    }
    if (held_ms >= BUTTON_SETUP_MS) {
        return (time_ms / 100) % 2 == 0;
    }
    switch (state) {
    case LED_SETUP:
        return (time_ms / 250) % 2 == 0;
    case LED_CONNECTING:
        return (time_ms / 1000) % 2 == 0;
    case LED_UPDATING:
        return true;
    case LED_RUNNING:
    default:
        return time_ms % 10000 < 50;
    }
}
