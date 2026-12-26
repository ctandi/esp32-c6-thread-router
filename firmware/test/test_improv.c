// SPDX-License-Identifier: MPL-2.0
// sources: components/provisioning/improv_frame.c
#include "improv_frame.h"
#include "test.h"

// Builds a message the way the browser does.
static size_t client_frame(uint8_t type, const uint8_t *data, size_t length, uint8_t *out)
{
    memcpy(out, "IMPROV\x01", 7);
    out[7] = type;
    out[8] = (uint8_t)length;
    memcpy(out + 9, data, length);
    uint8_t sum = 0;
    for (size_t i = 0; i < 9 + length; i++) {
        sum += out[i];
    }
    out[9 + length] = sum;
    out[10 + length] = '\n';
    return 11 + length;
}

static int feed(improv_parser_t *parser, const uint8_t *bytes, size_t n, improv_message_t *message, int *bad)
{
    int found = 0;
    *bad = 0;
    for (size_t i = 0; i < n; i++) {
        bool wrong;
        improv_message_t m;
        if (improv_parse(parser, bytes[i], &m, &wrong)) {
            *message = m;
            found++;
        }
        *bad += wrong;
    }
    return found;
}

int main(void)
{
    static improv_parser_t parser;
    uint8_t frame[IMPROV_FRAME_MAX];
    improv_message_t m;
    int bad;

    const uint8_t wifi[] = {IMPROV_CMD_WIFI, 14, 4, 'h', 'o', 'm', 'e', 8, 'p', 'a', 's', 's', 'w', 'o', 'r', 'd'};
    size_t n = client_frame(IMPROV_RPC, wifi, sizeof(wifi), frame);
    CHECK(feed(&parser, (const uint8_t *)"log line I IMPx\n", 16, &m, &bad) == 0);
    CHECK(feed(&parser, frame, n, &m, &bad) == 1);
    CHECK(bad == 0 && m.type == IMPROV_RPC && m.length == sizeof(wifi));

    char ssid[33], password[65];
    CHECK(improv_parse_wifi(m.data, m.length, ssid, sizeof(ssid), password, sizeof(password)));
    CHECK_STR(ssid, "home");
    CHECK_STR(password, "password");

    // Wrong lengths must be refused, not read past the end.
    uint8_t broken[sizeof(wifi)];
    memcpy(broken, wifi, sizeof(wifi));
    broken[2] = 200;
    CHECK(!improv_parse_wifi(broken, sizeof(broken), ssid, sizeof(ssid), password, sizeof(password)));
    memcpy(broken, wifi, sizeof(wifi));
    broken[7] = 100;
    CHECK(!improv_parse_wifi(broken, sizeof(broken), ssid, sizeof(ssid), password, sizeof(password)));
    CHECK(!improv_parse_wifi(wifi, 3, ssid, sizeof(ssid), password, sizeof(password)));
    char tiny[4];
    CHECK(!improv_parse_wifi(wifi, sizeof(wifi), tiny, sizeof(tiny), password, sizeof(password)));

    frame[n - 2] ^= 0xff;  // damage the checksum
    CHECK(feed(&parser, frame, n, &m, &bad) == 0);
    CHECK(bad == 1);

    // What the router sends is readable by the same rules, framed by line breaks.
    const char *strings[] = {"http://192.0.2.1/"};
    uint8_t data[64];
    size_t data_len = improv_result(IMPROV_CMD_STATE, strings, 1, data, sizeof(data));
    CHECK(data_len == 2 + 1 + strlen(strings[0]));
    n = improv_encode(IMPROV_RPC_RESULT, data, data_len, frame);
    CHECK(frame[0] == '\n' && frame[n - 1] == '\n');
    CHECK(feed(&parser, frame + 1, n - 1, &m, &bad) == 1);
    CHECK(m.type == IMPROV_RPC_RESULT && m.length == data_len);

    CHECK(improv_result(1, strings, 1, data, 10) == 0);
    CHECK(improv_result(IMPROV_CMD_SCAN, NULL, 0, data, sizeof(data)) == 2);
    return TEST_DONE();
}
