// SPDX-License-Identifier: MPL-2.0
// Version comparison and the self-test after an update. Tested on a PC.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SELFTEST_LIMIT_S 600

typedef enum { SELFTEST_WAIT, SELFTEST_ACCEPT, SELFTEST_ROLLBACK } selftest_result_t;

typedef struct {
    uint32_t elapsed_s;
    bool web_ok;
    bool wifi_connected;
    bool has_network;  // a Thread network is stored and switched on
    bool thread_ok;    // and the router is part of it
} selftest_input_t;

// Compares versions like 1.2.3 or 1.2.3-beta.4. Negative if a is older than b.
int version_compare(const char *a, const char *b);
bool version_is_valid(const char *version);
selftest_result_t selftest_step(const selftest_input_t *in);
