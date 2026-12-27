// SPDX-License-Identifier: MPL-2.0
#include "diag_logic.h"

#include <string.h>

// Difference of two totals. Unsigned arithmetic handles the wrap around; a huge
// result means the counter was reset.
static uint32_t delta(uint32_t from, uint32_t to)
{
    uint32_t d = to - from;
    return d > 0x7fffffffu ? 0 : d;
}

static uint16_t share(uint32_t part, uint32_t whole)
{
    if (whole == 0) {
        return 0;
    }
    uint64_t value = (uint64_t)part * 10000 / whole;
    return value > 10000 ? 10000 : (uint16_t)value;
}

void diag_rates_between(const diag_sample_t *from, const diag_sample_t *to, diag_rates_t *out)
{
    uint32_t unicast = delta(from->unicast, to->unicast);
    uint32_t attempts = delta(from->attempts, to->attempts);
    uint32_t interrupted = delta(from->interrupted, to->interrupted);
    uint32_t no_access = delta(from->no_access, to->no_access);
    uint32_t damaged = delta(from->damaged, to->damaged);
    out->attempts = attempts;
    out->lost = share(delta(from->lost, to->lost), unicast);
    out->retries = share(delta(from->retries, to->retries), unicast);
    out->interrupted = share(interrupted, attempts);
    // The radio reports our own interruptions as "channel not available" too.
    out->busy = share(no_access > interrupted ? no_access - interrupted : 0, attempts);
    out->damaged = share(damaged, delta(from->received, to->received) + damaged);
}

void diag_window_add(diag_window_t *w, const diag_sample_t *sample)
{
    w->samples[w->count % DIAG_WINDOW_SAMPLES] = *sample;
    w->count++;
}

void diag_window_rates(const diag_window_t *w, diag_rates_t *out)
{
    memset(out, 0, sizeof(*out));
    if (w->count < 2) {
        return;
    }
    uint32_t have = w->count < DIAG_WINDOW_SAMPLES ? w->count : DIAG_WINDOW_SAMPLES;
    const diag_sample_t *newest = &w->samples[(w->count - 1) % DIAG_WINDOW_SAMPLES];
    const diag_sample_t *oldest = &w->samples[(w->count - have) % DIAG_WINDOW_SAMPLES];
    diag_rates_between(oldest, newest, out);
}

void diag_history_add(diag_history_t *h, const diag_sample_t *sample)
{
    if (!h->started) {
        h->started = true;
        h->hour_start = *sample;
        return;
    }
    if (++h->samples >= 3600 / DIAG_SAMPLE_S) {
        diag_rates_between(&h->hour_start, sample, &h->hours[h->total_hours % DIAG_HISTORY_HOURS]);
        h->total_hours++;
        h->hour_start = *sample;
        h->samples = 0;
    }
}

size_t diag_history_get(const diag_history_t *h, diag_rates_t *out, size_t max)
{
    size_t have = h->total_hours < DIAG_HISTORY_HOURS ? h->total_hours : DIAG_HISTORY_HOURS;
    size_t n = have < max ? have : max;
    for (size_t i = 0; i < n; i++) {
        out[i] = h->hours[(h->total_hours - n + i) % DIAG_HISTORY_HOURS];
    }
    return n;
}

bool diag_signal_weak(diag_signal_t *s, bool connected, int rssi)
{
    if (!connected) {
        memset(s, 0, sizeof(*s));
        return false;
    }
    s->average = s->known ? s->average + (rssi * 16 - s->average) / 6 : rssi * 16;
    s->known = true;
    if (s->average < DIAG_RSSI_WEAK * 16) {
        s->weak = true;
    } else if (s->average > DIAG_RSSI_FINE * 16) {
        s->weak = false;
    }
    return s->weak;
}

health_level_t diag_health(const health_input_t *in, const char **reason)
{
    bool enough = in->rates.attempts >= DIAG_MIN_ATTEMPTS;
    if (!in->wifi_connected) {
        *reason = "Wi-Fi is not connected.";
        return HEALTH_POOR;
    }
    if (!in->has_network) {
        *reason = "No Thread network is set up yet.";
        return HEALTH_POOR;
    }
    if (!in->thread_on) {
        *reason = "Thread is switched off.";
        return HEALTH_POOR;
    }
    if (!in->thread_joined) {
        *reason = "Still joining the Thread network.";
        return HEALTH_POOR;
    }
    if (enough && in->rates.lost > 1000) {
        *reason = "Many Thread messages are getting lost.";
        return HEALTH_POOR;
    }
    if (enough && in->rates.interrupted > 500) {
        *reason = "The router's own Wi-Fi often interrupts Thread.";
        return HEALTH_FAIR;
    }
    if (enough && in->rates.lost > 200) {
        *reason = "Some Thread messages are getting lost.";
        return HEALTH_FAIR;
    }
    if (enough && in->rates.busy > 1000) {
        *reason = "The Thread channel is often busy. Another channel may be better.";
        return HEALTH_FAIR;
    }
    if (in->wifi_weak) {
        *reason = "The Wi-Fi signal is weak.";
        return HEALTH_FAIR;
    }
    if (in->free_memory < 40000) {
        *reason = "The router is low on memory.";
        return HEALTH_FAIR;
    }
    *reason = enough ? "No problems seen." : "No problems seen. Little Thread traffic so far, so losses cannot be judged.";
    return HEALTH_GOOD;
}

const char *diag_health_name(health_level_t level)
{
    static const char *const NAMES[] = {"Good", "Fair", "Poor"};
    return NAMES[level];
}
