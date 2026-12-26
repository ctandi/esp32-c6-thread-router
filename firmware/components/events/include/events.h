// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "event_ring.h"

// Records a short message for the user. Never pass passwords, keys or tokens.
void events_add(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
size_t events_snapshot(event_t *out, size_t max);
