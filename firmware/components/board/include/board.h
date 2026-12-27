// SPDX-License-Identifier: MPL-2.0
// Board specific hardware: antenna switch, status LED and the BOOT button.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "board_logic.h"

typedef void (*board_button_cb_t)(button_action_t action);

// The board named in the board file the installer wrote, or -1.
int board_file_read(void);

// board is a number from shared/boards.yaml, see board_choose().
void board_init(uint8_t board, bool external_antenna, board_button_cb_t on_button);
void board_set_led(led_state_t state);
