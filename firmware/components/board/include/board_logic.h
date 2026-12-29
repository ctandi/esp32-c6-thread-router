// SPDX-License-Identifier: MPL-2.0
// Button, light and board rules. No hardware calls, so they are tested on a PC.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BUTTON_SETUP_MS 5000
#define BUTTON_FACTORY_MS 12000

typedef enum { BUTTON_NONE, BUTTON_SETUP, BUTTON_FACTORY } button_action_t;

typedef enum { LED_CONNECTING, LED_SETUP, LED_RUNNING, LED_UPDATING } led_state_t;

// What releasing the button after held_ms does.
button_action_t button_action(uint32_t held_ms);

// Whether the LED is on, time_ms after start. held_ms is non-zero while the button is down.
bool led_on(led_state_t state, uint32_t time_ms, uint32_t held_ms);

// Board numbers that the code relies on. The whole list is in shared/boards.yaml.
#define BOARD_XIAO 0
#define BOARD_UNKNOWN 1  // any other ESP32-C6 board: no pins are driven

// The installer writes the chosen board into this free spot below the firmware.
#define BOARD_FILE_OFFSET 0xF000
#define BOARD_FILE_SIZE 12

// Names of the stored settings that decide the board. The radio firmware of USB mode reads
// them as well, without ever writing them (firmware-usb/).
#define SETTINGS_NAMESPACE "router"
#define SETTINGS_KEY_BOARD "board"
#define SETTINGS_KEY_BOARD_FILE "board_file"
#define SETTINGS_KEY_ANTENNA "ext_ant"
#define SETTINGS_KEY_WIFI_NAME "wifi_ssid"

typedef enum { LIGHT_NONE, LIGHT_PLAIN, LIGHT_RGB } light_kind_t;

typedef struct {
    const char *id;
    uint8_t light;                 // light_kind_t
    int8_t light_pin;              // -1 without a light
    uint8_t light_on;              // level that lights a plain LED
    int8_t light_power_pin;        // -1 if the light needs none
    uint8_t light_power_on;
    int8_t antenna_enable_pin;     // -1 without an antenna switch
    uint8_t antenna_enable_level;
    int8_t antenna_select_pin;
    uint8_t antenna_external_level;
} board_info_t;

// A number that is not in the list gives the unknown board.
const board_info_t *board_info(int number);
int board_count(void);
// -1 if there is no board with this id.
int board_number(const char *id);

// The board named in a board file, or -1 if the file is missing, damaged or unknown.
int board_file_parse(const uint8_t *data, size_t len);

typedef struct {
    int file;          // from the board file, -1 if there is none
    int applied;       // the board file's number when it was last applied, -1 if never
    int stored;        // board in the settings, -1 if never written
    bool wifi_stored;  // the router has been set up before
} board_inputs_t;

typedef struct {
    int board;    // the board to use and to store
    int applied;  // to remember, -1 for nothing
} board_choice_t;

// Which board the router is on. Runs at every start, before any pin is driven.
board_choice_t board_choose(board_inputs_t in);
