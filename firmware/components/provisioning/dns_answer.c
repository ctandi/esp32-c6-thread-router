// SPDX-License-Identifier: MPL-2.0
#include "captive_dns.h"

#include <string.h>

size_t captive_dns_answer(const uint8_t *q, size_t length, const uint8_t ip[4], uint8_t *out, size_t size)
{
    // A question has a 12 byte header, a name, a type and a class.
    if (length < 17 || (q[2] & 0x80) || q[4] != 0 || q[5] != 1) {
        return 0;
    }
    size_t pos = 12;
    while (pos < length && q[pos] != 0) {
        if (q[pos] > 63) {
            return 0;
        }
        pos += q[pos] + 1u;
    }
    if (pos + 5 > length) {
        return 0;
    }
    size_t question_end = pos + 5;
    int type = q[pos + 1] << 8 | q[pos + 2];
    size_t answer = type == 1 ? 16 : 0;  // only addresses of the old kind (A) exist here
    if (question_end + answer > size) {
        return 0;
    }
    memcpy(out, q, question_end);
    out[2] = 0x81;
    out[3] = 0x80;
    out[6] = 0;
    out[7] = answer ? 1 : 0;
    memset(out + 8, 0, 4);
    if (answer) {
        const uint8_t record[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, ip[0], ip[1], ip[2], ip[3]};
        memcpy(out + question_end, record, sizeof(record));
    }
    return question_end + answer;
}
