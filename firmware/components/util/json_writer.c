// SPDX-License-Identifier: MPL-2.0
#include "json_writer.h"

#include <stdio.h>
#include <string.h>

static void put(jw_t *w, const char *text, size_t n)
{
    if (w->overflow || w->len + n >= w->size) {
        w->overflow = true;
        return;
    }
    memcpy(w->buf + w->len, text, n);
    w->len += n;
    w->buf[w->len] = 0;
}

static void puts_(jw_t *w, const char *text)
{
    put(w, text, strlen(text));
}

static void put_string(jw_t *w, const char *s)
{
    puts_(w, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        char escaped[8];
        if (c == '"' || c == '\\') {
            escaped[0] = '\\';
            escaped[1] = (char)c;
            put(w, escaped, 2);
        } else if (c < 0x20 || c == 0x7f) {
            snprintf(escaped, sizeof(escaped), "\\u%04x", c);
            puts_(w, escaped);
        } else {
            put(w, s, 1);
        }
    }
    puts_(w, "\"");
}

static void start(jw_t *w, const char *key)
{
    if (w->comma) {
        puts_(w, ",");
    }
    if (key) {
        put_string(w, key);
        puts_(w, ":");
    }
    w->comma = true;
}

void jw_init(jw_t *w, char *buf, size_t size)
{
    *w = (jw_t){.buf = buf, .size = size};
    if (size) {
        buf[0] = 0;
    } else {
        w->overflow = true;
    }
}

void jw_object(jw_t *w, const char *key)
{
    start(w, key);
    puts_(w, "{");
    w->comma = false;
}

void jw_end_object(jw_t *w)
{
    puts_(w, "}");
    w->comma = true;
}

void jw_array(jw_t *w, const char *key)
{
    start(w, key);
    puts_(w, "[");
    w->comma = false;
}

void jw_end_array(jw_t *w)
{
    puts_(w, "]");
    w->comma = true;
}

void jw_str(jw_t *w, const char *key, const char *value)
{
    start(w, key);
    put_string(w, value);
}

void jw_int(jw_t *w, const char *key, long long value)
{
    char text[24];
    start(w, key);
    snprintf(text, sizeof(text), "%lld", value);
    puts_(w, text);
}

void jw_hundredths(jw_t *w, const char *key, long value)
{
    char text[24];
    start(w, key);
    long abs = value < 0 ? -value : value;
    snprintf(text, sizeof(text), "%s%ld.%02ld", value < 0 ? "-" : "", abs / 100, abs % 100);
    puts_(w, text);
}

void jw_bool(jw_t *w, const char *key, bool value)
{
    start(w, key);
    puts_(w, value ? "true" : "false");
}

void jw_null(jw_t *w, const char *key)
{
    start(w, key);
    puts_(w, "null");
}

void jw_hex(jw_t *w, const char *key, const uint8_t *data, size_t length)
{
    start(w, key);
    puts_(w, "\"");
    for (size_t i = 0; i < length; i++) {
        char text[3];
        snprintf(text, sizeof(text), "%02x", data[i]);
        puts_(w, text);
    }
    puts_(w, "\"");
}
