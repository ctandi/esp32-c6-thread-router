// SPDX-License-Identifier: MPL-2.0
#include "radio_tuner.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_coex_i154.h"
#include "esp_ieee802154.h"
#include "esp_timer.h"
#include "events.h"
#include "net_wifi.h"
#include "settings.h"
#include "thread_br.h"

#define TEST_PHASE_S (5 * 60)
#define TEST_CHUNK 15  // pings per call, so other jobs get a turn
#define TEST_INTERVAL_MS 2000
#define CHANNEL_CHECK_S (7 * 24 * 60 * 60)

static SemaphoreHandle_t s_lock;
static bool s_radio_on;
static uint32_t s_next_channel_check = CHANNEL_CHECK_S;
static bool s_channel_auto;
static radio_auto_t s_auto;
static uint8_t s_mode;
static bool s_prefer_thread;
static radio_test_t s_test;
static volatile bool s_stop_test;
// Totals at the start of the current period of the automatic mode.
static uint32_t s_attempts0, s_interrupted0, s_unicast0, s_lost0;
static bool s_period_started;

static uint32_t now_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

static void set_priority(bool prefer_thread)
{
    esp_ieee802154_coex_config_t config = {IEEE802154_IDLE, IEEE802154_LOW, IEEE802154_MIDDLE};
    if (prefer_thread) {
        config = (esp_ieee802154_coex_config_t){IEEE802154_LOW, IEEE802154_MIDDLE, IEEE802154_HIGH};
    }
    if (s_radio_on) {
        esp_ieee802154_set_coex_config(config);
    }
    s_prefer_thread = prefer_thread;
}

static bool configured_prefer_thread(void)
{
    return s_mode == RADIO_PREFER_THREAD || (s_mode == RADIO_AUTO && s_auto.prefer_thread);
}

void radio_tuner_init(bool radio_on)
{
    s_radio_on = radio_on;
    s_lock = xSemaphoreCreateMutex();
    radio_auto_init(&s_auto, now_s());
    radio_tuner_apply();
}

void radio_tuner_apply(void)
{
    static settings_t s;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    settings_get(&s);
    if (s.radio_mode != s_mode) {
        radio_auto_init(&s_auto, now_s());
        s_period_started = false;
    }
    s_mode = s.radio_mode;
    s_channel_auto = s.channel_auto;
    if (s_radio_on) {
        esp_ieee802154_set_cca_threshold(s.cca_threshold);
    }
    if (!s_test.running) {
        set_priority(configured_prefer_thread());
    }
    xSemaphoreGive(s_lock);
}

bool radio_tuner_prefers_thread(void)
{
    return s_prefer_thread;
}

// Once a week, if wanted: move to a much quieter channel.
static void maybe_change_channel(uint32_t now)
{
    if (!s_radio_on || !s_channel_auto || s_test.running || now < s_next_channel_check) {
        return;
    }
    s_next_channel_check = now + CHANNEL_CHECK_S;
    wifi_info_t wifi;
    net_wifi_get_info(&wifi);
    static channel_scan_t scan;
    if (radio_channel_scan(wifi.channel, &scan) != ESP_OK || scan.current < 11 || scan.suggested == scan.current) {
        return;
    }
    int now_level = scan.rssi[scan.current - 11], new_level = scan.rssi[scan.suggested - 11];
    bool leaves_wifi = scan.overlaps_wifi[scan.current - 11] && !scan.overlaps_wifi[scan.suggested - 11];
    // Moving has a cost for the devices, so only for a clear gain.
    if (leaves_wifi || (now_level != -128 && new_level != -128 && now_level - new_level >= 10)) {
        tbr_change_channel(scan.suggested, 300000);
    }
}

void radio_tuner_tick(uint32_t now, bool wifi_ok, uint32_t attempts, uint32_t interrupted, uint32_t unicast,
                      uint32_t lost)
{
    maybe_change_channel(now);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_mode != RADIO_AUTO || s_test.running) {
        s_period_started = false;
        xSemaphoreGive(s_lock);
        return;
    }
    if (!s_period_started) {
        s_period_started = true;
        s_attempts0 = attempts;
        s_interrupted0 = interrupted;
        s_unicast0 = unicast;
        s_lost0 = lost;
    }
    uint32_t sent = attempts - s_attempts0, messages = unicast - s_unicast0;
    radio_auto_input_t in = {
        .now_s = now,
        .wifi_ok = wifi_ok,
        .attempts = sent,
        .interrupted = sent ? (uint16_t)((uint64_t)(interrupted - s_interrupted0) * 10000 / sent) : 0,
        .lost = messages ? (uint16_t)((uint64_t)(lost - s_lost0) * 10000 / messages) : 0,
    };
    const char *reason = NULL;
    bool over = false;
    radio_action_t action = radio_auto_step(&s_auto, &in, &reason, &over);
    if (over) {
        s_period_started = false;
    }
    if (action != RADIO_KEEP) {
        set_priority(s_auto.prefer_thread);
        events_add("Radio: %s", reason);
    }
    xSemaphoreGive(s_lock);
}

static void add_result(radio_test_side_t *side, const tbr_ping_result_t *r)
{
    side->sent += r->sent;
    side->received += r->received;
    side->total_ms += r->avg_ms * r->received;
}

static void test_task(void *arg)
{
    int64_t start = esp_timer_get_time();
    // Balanced and Prefer Thread in turn, twice, so a passing disturbance hits both.
    for (int phase = 0; phase < 4 && !s_test.aborted; phase++) {
        bool prefer = phase % 2 == 1;
        set_priority(prefer);
        int64_t end = esp_timer_get_time() + (int64_t)TEST_PHASE_S * 1000000;
        while (esp_timer_get_time() < end) {
            if (s_stop_test || !net_wifi_is_connected()) {
                s_test.aborted = true;
                break;
            }
            tbr_ping_result_t r;
            if (tbr_ping_rloc16(s_test.device, TEST_CHUNK, TEST_INTERVAL_MS, &r) != ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(2000));
            }
            xSemaphoreTake(s_lock, portMAX_DELAY);
            add_result(prefer ? &s_test.prefer_thread : &s_test.balanced, &r);
            s_test.elapsed_s = (uint32_t)((esp_timer_get_time() - start) / 1000000);
            xSemaphoreGive(s_lock);
        }
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_test.verdict = radio_test_verdict(&s_test.balanced, &s_test.prefer_thread);
    s_test.running = false;
    s_test.finished = !s_test.aborted;
    set_priority(configured_prefer_thread());
    events_add(s_test.aborted ? "Radio test stopped early" : "Radio test finished");
    xSemaphoreGive(s_lock);
    vTaskDelete(NULL);
}

esp_err_t radio_test_start(uint16_t rloc16)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (!s_test.running) {
        memset(&s_test, 0, sizeof(s_test));
        s_test.running = true;
        s_test.device = rloc16;
        s_test.total_s = 4 * TEST_PHASE_S;
        s_stop_test = false;
        err = xTaskCreate(test_task, "radio_test", 3584, NULL, 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
        if (err != ESP_OK) {
            s_test.running = false;
        } else {
            events_add("Radio test started, about 20 minutes");
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

void radio_test_stop(void)
{
    s_stop_test = true;
}

void radio_test_get(radio_test_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_test;
    xSemaphoreGive(s_lock);
}

esp_err_t radio_channel_scan(int wifi_channel, channel_scan_t *out)
{
    memset(out, 0, sizeof(*out));
    esp_err_t err = tbr_energy_scan(out->rssi);
    if (err != ESP_OK) {
        return err;
    }
    int measured = 0;
    for (int i = 0; i < 16; i++) {
        measured += out->rssi[i] != -128;
    }
    if (measured < 12) {
        return ESP_FAIL;  // too many gaps to recommend a channel
    }
    for (int i = 0; i < 16; i++) {
        out->overlaps_wifi[i] = radio_overlaps_wifi(wifi_channel, 11 + i);
    }
    out->suggested = radio_best_channel(out->rssi, wifi_channel);
    static tbr_state_t state;
    tbr_get_state(&state);
    out->current = state.channel;
    return ESP_OK;
}

static radio_scan_state_t s_scan_state;  // the three are protected by s_lock
static channel_scan_t s_scan_result;
static int s_scan_wifi_channel;

static void scan_task(void *arg)
{
    static channel_scan_t scan;
    esp_err_t err = radio_channel_scan(s_scan_wifi_channel, &scan);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_scan_result = scan;
    s_scan_state = err == ESP_OK ? RADIO_SCAN_DONE : RADIO_SCAN_FAILED;
    xSemaphoreGive(s_lock);
    vTaskDelete(NULL);
}

esp_err_t radio_scan_start(int wifi_channel)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = ESP_ERR_INVALID_STATE;
    // A radio test pings for 20 minutes and a measurement would distort it.
    if (s_scan_state != RADIO_SCAN_RUNNING && !s_test.running) {
        s_scan_wifi_channel = wifi_channel;
        s_scan_state = RADIO_SCAN_RUNNING;
        err = xTaskCreate(scan_task, "channel_scan", 4096, NULL, 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
        if (err != ESP_OK) {
            s_scan_state = RADIO_SCAN_FAILED;
        }
    }
    xSemaphoreGive(s_lock);
    return err;
}

radio_scan_state_t radio_scan_get(channel_scan_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_scan_result;
    radio_scan_state_t state = s_scan_state;
    xSemaphoreGive(s_lock);
    return state;
}
