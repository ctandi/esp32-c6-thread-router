// SPDX-License-Identifier: MPL-2.0
#include "backoff.h"

backoff_step_t backoff_step(uint32_t attempt)
{
    backoff_step_t step = {0, false};
    if (attempt <= BACKOFF_QUICK_TRIES) {
        step.known_channel = true;
        return step;
    }
    uint32_t n = attempt - BACKOFF_QUICK_TRIES - 1;
    step.delay_s = n >= 16 ? BACKOFF_MAX_S : (2u << n);
    if (step.delay_s > BACKOFF_MAX_S) {
        step.delay_s = BACKOFF_MAX_S;
    }
    return step;
}
