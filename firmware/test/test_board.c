// SPDX-License-Identifier: MPL-2.0
// sources: components/board/board_logic.c
#include <string.h>
#include "board_logic.h"
#include "board_files_gen.h"
#include "test.h"

static int chosen(int file, int applied, int stored, bool wifi)
{
    return board_choose((board_inputs_t){file, applied, stored, wifi}).board;
}

static void boards(void)
{
    // What the installer writes is read back as the same board.
    int files = sizeof(BOARD_FILES) / sizeof(BOARD_FILES[0]);
    CHECK(files == board_count());
    for (int i = 0; i < files; i++) {
        CHECK(board_file_parse(BOARD_FILES[i], BOARD_FILE_SIZE) == i);
        CHECK(board_number(board_info(i)->id) == i);
    }
    // A missing, short, damaged or unknown file means none.
    uint8_t bad[BOARD_FILE_SIZE];
    memset(bad, 0xFF, sizeof(bad));
    CHECK(board_file_parse(bad, sizeof(bad)) == -1);
    CHECK(board_file_parse(BOARD_FILES[0], BOARD_FILE_SIZE - 1) == -1);
    for (int byte = 0; byte < BOARD_FILE_SIZE; byte++) {
        memcpy(bad, BOARD_FILES[0], sizeof(bad));
        bad[byte] ^= 1;
        CHECK(board_file_parse(bad, sizeof(bad)) == -1);
    }
    CHECK(board_number("no_such_board") == -1);
    CHECK(board_info(200)->light == LIGHT_NONE);
    CHECK(board_info(200)->antenna_enable_pin == -1);
    CHECK(board_info(BOARD_UNKNOWN)->light == LIGHT_NONE);
    CHECK(board_info(BOARD_XIAO)->light_pin == 15);

    // New installation with a board file.
    CHECK(chosen(0, -1, -1, false) == 0);
    CHECK(board_choose((board_inputs_t){0, -1, -1, false}).applied == 0);
    // Another board picked in the installer, settings kept.
    CHECK(chosen(1, 0, 0, true) == 1);
    // Changed by hand in the settings: that survives restarts, the file does not override it.
    CHECK(chosen(0, 0, 1, true) == 1);
    CHECK(board_choose((board_inputs_t){0, 0, 1, true}).applied == 0);
    // Updated over the network from beta.1 or beta.2 on a XIAO: nothing stored but Wi-Fi.
    CHECK(chosen(-1, -1, -1, true) == BOARD_XIAO);
    // The same, after choosing "other board" there.
    CHECK(chosen(-1, -1, 1, true) == BOARD_UNKNOWN);
    // Nothing known at all: drive nothing.
    CHECK(chosen(-1, -1, -1, false) == BOARD_UNKNOWN);
    // After a factory reset the board is still stored, the Wi-Fi login is not.
    CHECK(chosen(-1, -1, 0, false) == BOARD_XIAO);
    CHECK(chosen(0, 0, 0, false) == 0);
    // A board from a newer version stays stored, and drives nothing here.
    CHECK(chosen(-1, -1, 99, true) == 99);
    CHECK(board_info(99)->light == LIGHT_NONE);

    // USB mode reads the same things and stores nothing (firmware-usb/).
    // Installed for USB on an erased board: the installer's board file counts.
    CHECK(chosen(4, -1, -1, false) == 4);
    // Coming from Wi-Fi mode without erasing, same board file: the stored board counts.
    CHECK(chosen(0, 0, 0, true) == 0);
    // Coming from beta.1 or beta.2 on a XIAO, installed again with "XIAO" chosen.
    CHECK(chosen(0, -1, -1, true) == 0);
}

int main(void)
{
    // A short press does nothing, so a bumped button is harmless.
    CHECK(button_action(100) == BUTTON_NONE);
    CHECK(button_action(4999) == BUTTON_NONE);
    CHECK(button_action(5000) == BUTTON_SETUP);
    CHECK(button_action(11999) == BUTTON_SETUP);
    CHECK(button_action(12000) == BUTTON_FACTORY);

    CHECK(led_on(LED_RUNNING, 10, 0));
    CHECK(!led_on(LED_RUNNING, 5000, 0));
    CHECK(led_on(LED_UPDATING, 12345, 0));
    CHECK(led_on(LED_SETUP, 0, 0) != led_on(LED_SETUP, 250, 0));
    CHECK(led_on(LED_CONNECTING, 0, 0) != led_on(LED_CONNECTING, 1000, 0));
    // While the button is held long enough for a factory reset the LED stays on.
    CHECK(led_on(LED_RUNNING, 5000, 12500));
    boards();
    return TEST_DONE();
}
