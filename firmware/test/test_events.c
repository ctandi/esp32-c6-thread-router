// SPDX-License-Identifier: MPL-2.0
// sources: components/events/event_ring.c
#include "event_ring.h"
#include "test.h"

int main(void)
{
    static event_ring_t ring;
    static event_t out[EVENT_COUNT];
    CHECK(event_ring_get(&ring, out, EVENT_COUNT) == 0);
    for (int i = 0; i < EVENT_COUNT + 5; i++) {
        char text[16];
        snprintf(text, sizeof(text), "event %d", i);
        event_ring_add(&ring, i, text);
    }
    CHECK(event_ring_get(&ring, out, EVENT_COUNT) == EVENT_COUNT);
    CHECK_STR(out[0].text, "event 36");
    CHECK(out[0].uptime_s == 36);
    CHECK_STR(out[EVENT_COUNT - 1].text, "event 5");
    CHECK(event_ring_get(&ring, out, 3) == 3);

    char long_text[300];
    memset(long_text, 'x', sizeof(long_text));
    long_text[sizeof(long_text) - 1] = 0;
    event_ring_add(&ring, 1, long_text);
    event_ring_get(&ring, out, 1);
    CHECK(strlen(out[0].text) == EVENT_TEXT_MAX - 1);
    return TEST_DONE();
}
