// SPDX-License-Identifier: MPL-2.0
// Message format of Improv Wi-Fi over a serial line (improv-wifi.com/serial).
// No hardware calls, so it is tested on a PC.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IMPROV_DATA_MAX 255
#define IMPROV_FRAME_MAX (11 + IMPROV_DATA_MAX + 1)

enum { IMPROV_CURRENT_STATE = 1, IMPROV_ERROR_STATE = 2, IMPROV_RPC = 3, IMPROV_RPC_RESULT = 4 };
enum { IMPROV_STATE_READY = 2, IMPROV_STATE_PROVISIONING = 3, IMPROV_STATE_PROVISIONED = 4 };
enum { IMPROV_ERR_NONE = 0, IMPROV_ERR_INVALID_RPC = 1, IMPROV_ERR_UNKNOWN_RPC = 2, IMPROV_ERR_CONNECT = 3 };
enum { IMPROV_CMD_WIFI = 1, IMPROV_CMD_STATE = 2, IMPROV_CMD_INFO = 3, IMPROV_CMD_SCAN = 4 };

typedef struct {
    size_t length;  // bytes collected so far
    uint8_t bytes[IMPROV_FRAME_MAX];
} improv_parser_t;

typedef struct {
    uint8_t type;
    uint8_t length;
    const uint8_t *data;
} improv_message_t;

// Feed one byte. Returns true when a complete message with a correct checksum is ready.
// bad_checksum is set when a complete message had a wrong one.
bool improv_parse(improv_parser_t *parser, uint8_t byte, improv_message_t *message, bool *bad_checksum);

// Writes one message, framed by line breaks, into out (IMPROV_FRAME_MAX bytes). Returns its size.
size_t improv_encode(uint8_t type, const uint8_t *data, size_t length, uint8_t *out);

// Builds the data of an RPC result from strings. Returns 0 if they do not fit.
size_t improv_result(uint8_t command, const char *const *strings, size_t count, uint8_t *out, size_t size);

// Splits the data of a "set Wi-Fi" command. Returns false if it is malformed.
bool improv_parse_wifi(const uint8_t *data, size_t length, char *ssid, size_t ssid_size, char *password,
                       size_t password_size);
