// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Reads pairs of hex digits. Returns the number of bytes, or -1 if the text is
// not valid hex or does not fit.
int hex_decode(const char *text, size_t text_length, uint8_t *out, size_t size);
// Writes 2*length characters and a final zero.
void hex_encode(const uint8_t *data, size_t length, char *out);
