// SPDX-License-Identifier: MPL-2.0
// Writes JSON into a fixed buffer. Plain C, tested on a PC.
// key is NULL inside arrays and for the outermost value.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *buf;
    size_t size;
    size_t len;
    bool comma;
    bool overflow;  // the buffer was too small; the text is not valid
} jw_t;

void jw_init(jw_t *w, char *buf, size_t size);
void jw_object(jw_t *w, const char *key);
void jw_end_object(jw_t *w);
void jw_array(jw_t *w, const char *key);
void jw_end_array(jw_t *w);
void jw_str(jw_t *w, const char *key, const char *value);
void jw_int(jw_t *w, const char *key, long long value);
// A number given in hundredths: 1234 is written as 12.34.
void jw_hundredths(jw_t *w, const char *key, long value);
void jw_bool(jw_t *w, const char *key, bool value);
void jw_null(jw_t *w, const char *key);
// Bytes as a hex string.
void jw_hex(jw_t *w, const char *key, const uint8_t *data, size_t length);
