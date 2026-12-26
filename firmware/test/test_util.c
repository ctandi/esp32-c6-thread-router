// SPDX-License-Identifier: MPL-2.0
// sources: components/util/json_writer.c components/util/hex.c
#include "hex.h"
#include "json_writer.h"
#include "test.h"

int main(void)
{
    char buf[256];
    jw_t w;
    jw_init(&w, buf, sizeof(buf));
    jw_object(&w, NULL);
    jw_str(&w, "name", "a \"b\" \\ c\n\x01");
    jw_int(&w, "big", 5000000000LL);
    jw_hundredths(&w, "loss", 1205);
    jw_hundredths(&w, "neg", -5);
    jw_array(&w, "list");
    jw_bool(&w, NULL, true);
    jw_null(&w, NULL);
    jw_object(&w, NULL);
    jw_end_object(&w);
    jw_end_array(&w);
    jw_array(&w, "empty");
    jw_end_array(&w);
    const uint8_t bytes[] = {0x00, 0xab, 0xff};
    jw_hex(&w, "hex", bytes, 3);
    jw_end_object(&w);
    CHECK(!w.overflow);
    CHECK_STR(buf, "{\"name\":\"a \\\"b\\\" \\\\ c\\u000a\\u0001\",\"big\":5000000000,\"loss\":12.05,\"neg\":-0.05,"
                   "\"list\":[true,null,{}],\"empty\":[],\"hex\":\"00abff\"}");

    char small[10];
    jw_init(&w, small, sizeof(small));
    jw_str(&w, NULL, "much too long for this");
    CHECK(w.overflow);
    CHECK(strlen(small) < sizeof(small));

    uint8_t out[4];
    CHECK(hex_decode("0aFF10", 6, out, sizeof(out)) == 3);
    CHECK(out[0] == 0x0a && out[1] == 0xff && out[2] == 0x10);
    CHECK(hex_decode("0a0", 3, out, sizeof(out)) == -1);
    CHECK(hex_decode("zz", 2, out, sizeof(out)) == -1);
    CHECK(hex_decode("0011223344", 10, out, sizeof(out)) == -1);
    char text[7];
    hex_encode(bytes, 3, text);
    CHECK_STR(text, "00abff");
    return TEST_DONE();
}
