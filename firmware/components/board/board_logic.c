// SPDX-License-Identifier: MPL-2.0
#include "board_logic.h"

#include <string.h>
#include "boards_gen.h"

#define BOARD_COUNT ((int)(sizeof(BOARD_TABLE) / sizeof(BOARD_TABLE[0])))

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

int board_count(void)
{
    return BOARD_COUNT;
}

const board_info_t *board_info(int number)
{
    return &BOARD_TABLE[number >= 0 && number < BOARD_COUNT ? number : BOARD_UNKNOWN];
}

int board_number(const char *id)
{
    for (int i = 0; id && i < BOARD_COUNT; i++) {
        if (strcmp(id, BOARD_TABLE[i].id) == 0) {
            return i;
        }
    }
    return -1;
}

// The usual CRC-32, as zlib and therefore the build tools compute it.
static uint32_t crc32_of(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1));
        }
    }
    return ~crc;
}

int board_file_parse(const uint8_t *data, size_t len)
{
    // "ETRB", format version 1, board number, two zero bytes, CRC-32 of those eight bytes.
    if (len < BOARD_FILE_SIZE || memcmp(data, "ETRB", 4) != 0 || data[4] != 1) {
        return -1;
    }
    uint32_t crc = (uint32_t)data[8] | (uint32_t)data[9] << 8 | (uint32_t)data[10] << 16 | (uint32_t)data[11] << 24;
    if (crc != crc32_of(data, 8) || data[5] >= BOARD_COUNT) {
        return -1;
    }
    return data[5];
}

board_choice_t board_choose(board_inputs_t in)
{
    board_choice_t out = {.board = BOARD_UNKNOWN, .applied = in.applied};
    if (in.file >= 0 && in.file != in.applied) {
        // A new installation, or one where another board was picked.
        out.board = in.file;
        out.applied = in.file;
    } else if (in.stored >= 0) {
        // Also a number this version does not know, after going back: it drives no pins.
        out.board = in.stored;
    } else if (in.wifi_stored) {
        // Set up by 0.1.0-beta.1 or beta.2, which were only made for the XIAO.
        out.board = BOARD_XIAO;
    }
    return out;
}
