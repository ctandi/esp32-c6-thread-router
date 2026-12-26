// SPDX-License-Identifier: MPL-2.0
#include "events.h"

#include <stdarg.h>
#include <stdio.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static event_ring_t s_ring;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

void events_add(const char *fmt, ...)
{
    char text[EVENT_TEXT_MAX];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    ESP_LOGI("event", "%s", text);
    uint32_t uptime = (uint32_t)(esp_timer_get_time() / 1000000);
    portENTER_CRITICAL(&s_mux);
    event_ring_add(&s_ring, uptime, text);
    portEXIT_CRITICAL(&s_mux);
}

size_t events_snapshot(event_t *out, size_t max)
{
    portENTER_CRITICAL(&s_mux);
    size_t n = event_ring_get(&s_ring, out, max);
    portEXIT_CRITICAL(&s_mux);
    return n;
}
