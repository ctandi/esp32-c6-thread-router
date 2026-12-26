// SPDX-License-Identifier: MPL-2.0
// Board specific hardware: antenna switch, status LED and the BOOT button.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "board_logic.h"

typedef void (*board_button_cb_t)(button_action_t action);

// board is a board_type_t from the settings (0 = XIAO ESP32-C6, 1 = other).
void board_init(uint8_t board, bool external_antenna, board_button_cb_t on_button);
void board_set_led(led_state_t state);
