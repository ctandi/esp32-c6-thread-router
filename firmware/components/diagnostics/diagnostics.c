// SPDX-License-Identifier: MPL-2.0
#include "diagnostics.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/temperature_sensor.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "events.h"
#include "radio_tuner.h"
#include "settings.h"

#define SETTLE_S 120

static SemaphoreHandle_t s_lock;
static diag_snapshot_t s_now;
static diag_window_t s_window;
static diag_history_t s_history;
static temperature_sensor_handle_t s_temperature;
static uint8_t s_radio_mode;

static uint32_t uptime_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

static void collect(void)
{
    static diag_snapshot_t s;
    static settings_t settings;
    memset(&s, 0, sizeof(s));
    tbr_get_state(&s.thread);
    tbr_get_counters(&s.counters);
    s.devices = tbr_count_hosts();
    net_wifi_get_info(&s.wifi);
    static diag_signal_t signal;
    s.wifi_weak = diag_signal_weak(&signal, s.wifi.connected, s.wifi.rssi);
    s.interrupted = radio_tuner_interrupted();
    tbr_release_stuck_scan();
    s.free_memory = esp_get_free_heap_size();
    s.lowest_free_memory = esp_get_minimum_free_heap_size();
    float celsius;
    if (s_temperature && temperature_sensor_get_celsius(s_temperature, &celsius) == ESP_OK) {
        s.temperature_tenths = (int)(celsius * 10);
        s.has_temperature = true;
    }
    settings_get(&settings);
    s_radio_mode = settings.radio_mode;

    const tbr_counters_t *c = &s.counters;
    diag_sample_t sample = {
        .unicast = c->tx_ack_requested,
        .attempts = c->tx_total + c->tx_retry,
        .lost = c->tx_direct_expired + c->tx_indirect_expired,
        .retries = c->tx_retry,
        .interrupted = s.interrupted,
        .no_access = c->tx_err_cca,
        .received = c->rx_total,
        .damaged = c->rx_err_fcs,
    };
    if (radio_tuner_prefers_thread()) {
        net_wifi_check_gateway();
    }
    radio_tuner_tick(uptime_s(), s.wifi.connected && net_wifi_gateway_ok(), sample.attempts, sample.interrupted,
                     sample.unicast, sample.lost);

    xSemaphoreTake(s_lock, portMAX_DELAY);
    // Right after the start Wi-Fi is busy connecting and cuts off most of what Thread sends.
    // That says nothing about normal operation, so the percentages begin after it.
    if (uptime_s() >= SETTLE_S) {
        diag_window_add(&s_window, &sample);
        diag_history_add(&s_history, &sample);
    }
    diag_window_rates(&s_window, &s.rates);
    s_now = s;
    xSemaphoreGive(s_lock);
}

// Fills the parts that are cheap and should be current, then rates the health.
static void refresh(diag_snapshot_t *s)
{
    s->uptime_s = uptime_s();
    s->radio_mode = s_radio_mode;
    s->prefer_thread = radio_tuner_prefers_thread();
    health_input_t in = {
        .thread_on = s->thread.role != TBR_ROLE_DISABLED,
        .thread_joined = s->thread.role >= TBR_ROLE_CHILD,
        .has_network = s->thread.has_dataset,
        .wifi_connected = s->wifi.connected,
        .wifi_weak = s->wifi_weak,
        .rates = s->rates,
        .free_memory = s->free_memory,
    };
    s->health = diag_health(&in, &s->health_reason);
}

static void sample_once(void)
{
    collect();
    static diag_snapshot_t s;
    static health_level_t last = HEALTH_GOOD;
    static bool first = true;
    diag_get(&s);
    if (!first && s.health != last) {
        events_add("Health is now %s: %s", diag_health_name(s.health), s.health_reason);
    }
    if (s.uptime_s > 60) {
        first = false;
    }
    last = s.health;
}

static void diag_task(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(DIAG_SAMPLE_S * 1000));
        sample_once();
    }
}

void diag_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
    if (temperature_sensor_install(&config, &s_temperature) == ESP_OK) {
        temperature_sensor_enable(s_temperature);
    }
    sample_once();
    xTaskCreate(diag_task, "diag", 3584, NULL, 2, NULL);
}

void diag_get(diag_snapshot_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_now;
    xSemaphoreGive(s_lock);
    refresh(out);
}

size_t diag_get_history(diag_rates_t *out, size_t max)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    size_t n = diag_history_get(&s_history, out, max);
    xSemaphoreGive(s_lock);
    return n;
}

const char *diag_restart_reason(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restart requested";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "power dip";
    case ESP_RST_USB: return "USB";
    default: return "other";
    }
}

static const char *role_name(tbr_role_t role)
{
    static const char *const NAMES[] = {"disabled", "detached", "child", "router", "leader"};
    return NAMES[role];
}

void diag_write_value(jw_t *w, const char *key, entity_id_t id, const diag_snapshot_t *s)
{
    static const char *const MODES[] = {"Balanced", "Prefer Thread", "Automatic"};
    // No "default": the compiler then insists that every entry is handled here.
    switch (id) {
    case ENTITY_health: jw_str(w, key, diag_health_name(s->health)); break;
    case ENTITY_health_reason: jw_str(w, key, s->health_reason); break;
    case ENTITY_lost_messages: jw_hundredths(w, key, s->rates.lost); break;
    case ENTITY_interrupted_by_wifi: jw_hundredths(w, key, s->rates.interrupted); break;
    case ENTITY_channel_busy: jw_hundredths(w, key, s->rates.busy); break;
    case ENTITY_retries: jw_hundredths(w, key, s->rates.retries); break;
    case ENTITY_damaged_frames: jw_hundredths(w, key, s->rates.damaged); break;
    case ENTITY_thread_role: jw_str(w, key, role_name(s->thread.role)); break;
    case ENTITY_thread_channel:
        s->thread.has_dataset ? jw_int(w, key, s->thread.channel) : jw_null(w, key);
        break;
    case ENTITY_thread_network_name: jw_str(w, key, s->thread.network_name); break;
    case ENTITY_thread_devices: jw_int(w, key, s->devices); break;
    case ENTITY_thread_neighbors: jw_int(w, key, s->thread.neighbors); break;
    case ENTITY_thread_children: jw_int(w, key, s->thread.children); break;
    case ENTITY_thread_routers: jw_int(w, key, s->thread.routers); break;
    case ENTITY_other_border_routers: jw_int(w, key, s->thread.other_border_routers); break;
    case ENTITY_thread_rx_packets: jw_int(w, key, s->counters.ip_rx); break;
    case ENTITY_thread_tx_packets: jw_int(w, key, s->counters.ip_tx); break;
    case ENTITY_routed_in_packets: jw_int(w, key, s->counters.routed_in); break;
    case ENTITY_routed_out_packets: jw_int(w, key, s->counters.routed_out); break;
    case ENTITY_wifi_signal: s->wifi.connected ? jw_int(w, key, s->wifi.rssi) : jw_null(w, key); break;
    case ENTITY_wifi_channel: s->wifi.connected ? jw_int(w, key, s->wifi.channel) : jw_null(w, key); break;
    case ENTITY_wifi_reconnects: jw_int(w, key, s->wifi.reconnects); break;
    case ENTITY_uptime: jw_int(w, key, s->uptime_s); break;
    case ENTITY_free_memory: jw_int(w, key, s->free_memory); break;
    case ENTITY_lowest_free_memory: jw_int(w, key, s->lowest_free_memory); break;
    case ENTITY_temperature:
        s->has_temperature ? jw_hundredths(w, key, s->temperature_tenths * 10L) : jw_null(w, key);
        break;
    case ENTITY_restart_reason: jw_str(w, key, diag_restart_reason()); break;
    case ENTITY_radio_mode: jw_str(w, key, MODES[s->radio_mode <= 2 ? s->radio_mode : 0]); break;
    case ENTITY_radio_priority: jw_str(w, key, MODES[s->prefer_thread ? 1 : 0]); break;
    case ENTITY_COUNT: break;
    }
}

void diag_write_values(jw_t *w, const diag_snapshot_t *s)
{
#define ENTITY_AS_KEY(id, key, ...) key,
    static const char *const KEYS[] = {ENTITY_LIST(ENTITY_AS_KEY)};
#undef ENTITY_AS_KEY
    jw_object(w, "values");
    for (int i = 0; i < ENTITY_COUNT; i++) {
        diag_write_value(w, KEYS[i], (entity_id_t)i, s);
    }
    jw_end_object(w);
}
