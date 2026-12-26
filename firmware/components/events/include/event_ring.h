// SPDX-License-Identifier: MPL-2.0
// A short list of things that happened, newest first. Plain C, tested on a PC.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define EVENT_TEXT_MAX 96
#define EVENT_COUNT 32

typedef struct {
    uint32_t uptime_s;
    char text[EVENT_TEXT_MAX];
} event_t;

typedef struct {
    event_t items[EVENT_COUNT];
    uint32_t total;
} event_ring_t;

void event_ring_add(event_ring_t *ring, uint32_t uptime_s, const char *text);

// Copies up to max events, newest first. Returns how many.
size_t event_ring_get(const event_ring_t *ring, event_t *out, size_t max);
