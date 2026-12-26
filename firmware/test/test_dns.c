// SPDX-License-Identifier: MPL-2.0
// sources: components/provisioning/dns_answer.c
#include "captive_dns.h"
#include "test.h"

int main(void)
{
    const uint8_t ip[4] = {192, 168, 4, 1};
    uint8_t q[] = {0xab, 0xcd, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 3, 'f', 'o', 'o', 0, 0, 1, 0, 1};
    uint8_t out[64];
    size_t n = captive_dns_answer(q, sizeof(q), ip, out, sizeof(out));
    CHECK(n == sizeof(q) + 16);
    CHECK(out[0] == 0xab && out[2] == 0x81 && out[7] == 1);
    CHECK(memcmp(out + n - 4, ip, 4) == 0);

    q[sizeof(q) - 3] = 28;  // a question for another kind of address gets no record
    n = captive_dns_answer(q, sizeof(q), ip, out, sizeof(out));
    CHECK(n == sizeof(q) && out[7] == 0);

    CHECK(captive_dns_answer(q, 10, ip, out, sizeof(out)) == 0);
    CHECK(captive_dns_answer(q, sizeof(q), ip, out, 20) == 0);
    q[12] = 200;  // a label that points outside
    CHECK(captive_dns_answer(q, sizeof(q), ip, out, sizeof(out)) == 0);
    q[12] = 63;
    CHECK(captive_dns_answer(q, sizeof(q), ip, out, sizeof(out)) == 0);
    return TEST_DONE();
}
