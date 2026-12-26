// SPDX-License-Identifier: MPL-2.0
#include "hex.h"

static int digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

int hex_decode(const char *text, size_t text_length, uint8_t *out, size_t size)
{
    if (text_length % 2 != 0 || text_length / 2 > size) {
        return -1;
    }
    for (size_t i = 0; i < text_length; i += 2) {
        int high = digit(text[i]), low = digit(text[i + 1]);
        if (high < 0 || low < 0) {
            return -1;
        }
        out[i / 2] = (uint8_t)(high << 4 | low);
    }
    return (int)(text_length / 2);
}

void hex_encode(const uint8_t *data, size_t length, char *out)
{
    static const char DIGITS[] = "0123456789abcdef";
    for (size_t i = 0; i < length; i++) {
        out[2 * i] = DIGITS[data[i] >> 4];
        out[2 * i + 1] = DIGITS[data[i] & 0xf];
    }
    out[2 * length] = 0;
}
