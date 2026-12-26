// SPDX-License-Identifier: MPL-2.0
#include "event_ring.h"

#include <stdio.h>

void event_ring_add(event_ring_t *ring, uint32_t uptime_s, const char *text)
{
    event_t *e = &ring->items[ring->total % EVENT_COUNT];
    e->uptime_s = uptime_s;
    snprintf(e->text, sizeof(e->text), "%s", text);
    ring->total++;
}

size_t event_ring_get(const event_ring_t *ring, event_t *out, size_t max)
{
    size_t have = ring->total < EVENT_COUNT ? ring->total : EVENT_COUNT;
    size_t n = have < max ? have : max;
    for (size_t i = 0; i < n; i++) {
        out[i] = ring->items[(ring->total - 1 - i) % EVENT_COUNT];
    }
    return n;
}
