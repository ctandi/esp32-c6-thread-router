// SPDX-License-Identifier: MPL-2.0
#include "improv_frame.h"

#include <string.h>

static const uint8_t HEADER[7] = {'I', 'M', 'P', 'R', 'O', 'V', 1};

bool improv_parse(improv_parser_t *p, uint8_t byte, improv_message_t *message, bool *bad_checksum)
{
    *bad_checksum = false;
    if (p->length < sizeof(HEADER)) {
        if (byte != HEADER[p->length]) {
            p->length = byte == HEADER[0] ? 1 : 0;
            p->bytes[0] = byte;
            return false;
        }
        p->bytes[p->length++] = byte;
        return false;
    }
    p->bytes[p->length++] = byte;
    // header (7), type, length, data, checksum
    if (p->length < 9 || p->length < (size_t)10 + p->bytes[8]) {
        return false;
    }
    uint8_t sum = 0;
    for (size_t i = 0; i + 1 < p->length; i++) {
        sum += p->bytes[i];
    }
    p->length = 0;
    if (sum != byte) {
        *bad_checksum = true;
        return false;
    }
    message->type = p->bytes[7];
    message->length = p->bytes[8];
    message->data = &p->bytes[9];
    return true;
}

size_t improv_encode(uint8_t type, const uint8_t *data, size_t length, uint8_t *out)
{
    if (length > IMPROV_DATA_MAX) {
        return 0;
    }
    size_t n = 0;
    // The leading line break ends whatever log line the browser was reading.
    out[n++] = '\n';
    memcpy(out + n, HEADER, sizeof(HEADER));
    n += sizeof(HEADER);
    out[n++] = type;
    out[n++] = (uint8_t)length;
    memcpy(out + n, data, length);
    n += length;
    uint8_t sum = 0;
    for (size_t i = 1; i < n; i++) {
        sum += out[i];
    }
    out[n++] = sum;
    out[n++] = '\n';
    return n;
}

size_t improv_result(uint8_t command, const char *const *strings, size_t count, uint8_t *out, size_t size)
{
    size_t n = 2;
    for (size_t i = 0; i < count; i++) {
        size_t len = strlen(strings[i]);
        if (len > 255 || n + 1 + len > size || n + 1 + len > IMPROV_DATA_MAX) {
            return 0;
        }
        out[n++] = (uint8_t)len;
        memcpy(out + n, strings[i], len);
        n += len;
    }
    out[0] = command;
    out[1] = (uint8_t)(n - 2);
    return n;
}

bool improv_parse_wifi(const uint8_t *data, size_t length, char *ssid, size_t ssid_size, char *password,
                       size_t password_size)
{
    // command, total length, ssid length, ssid, password length, password
    if (length < 4 || data[0] != IMPROV_CMD_WIFI || (size_t)data[1] + 2 != length) {
        return false;
    }
    size_t ssid_len = data[2];
    if (ssid_len == 0 || ssid_len >= ssid_size || 3 + ssid_len >= length) {
        return false;
    }
    size_t pass_len = data[3 + ssid_len];
    if (pass_len >= password_size || 4 + ssid_len + pass_len != length) {
        return false;
    }
    memcpy(ssid, data + 3, ssid_len);
    ssid[ssid_len] = 0;
    memcpy(password, data + 4 + ssid_len, pass_len);
    password[pass_len] = 0;
    return true;
}
