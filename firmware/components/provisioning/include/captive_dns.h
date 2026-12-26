// SPDX-License-Identifier: MPL-2.0
// On the setup hotspot every name points to the router, so phones open the
// setup page by themselves.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Builds the answer to a DNS question. Returns its size, or 0 to stay silent.
size_t captive_dns_answer(const uint8_t *query, size_t length, const uint8_t ip[4], uint8_t *out, size_t size);
void captive_dns_start(void);
