// SPDX-License-Identifier: MPL-2.0
// sources: components/net_wifi/backoff.c
#include "backoff.h"
#include "test.h"

int main(void)
{
    for (uint32_t i = 1; i <= BACKOFF_QUICK_TRIES; i++) {
        CHECK(backoff_step(i).delay_s == 0);
        CHECK(backoff_step(i).known_channel);
    }
    uint32_t last = 0;
    for (uint32_t i = BACKOFF_QUICK_TRIES + 1; i < 2000; i++) {
        backoff_step_t step = backoff_step(i);
        CHECK(!step.known_channel);
        CHECK(step.delay_s >= last && step.delay_s >= 2 && step.delay_s <= BACKOFF_MAX_S);
        last = step.delay_s;
    }
    CHECK(last == BACKOFF_MAX_S);
    CHECK(backoff_step(UINT32_MAX).delay_s == BACKOFF_MAX_S);
    return TEST_DONE();
}
