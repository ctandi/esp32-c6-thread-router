// SPDX-License-Identifier: MPL-2.0
// sources: components/radio_tuner/radio_logic.c
#include "radio_logic.h"
#include "test.h"

static radio_auto_t state;
static const char *reason;
static bool over;

static radio_action_t step(uint32_t now, bool wifi_ok, uint32_t attempts, int interrupted, int lost)
{
    radio_auto_input_t in = {.now_s = now, .wifi_ok = wifi_ok, .attempts = attempts,
                             .interrupted = (uint16_t)interrupted, .lost = (uint16_t)lost};
    return radio_auto_step(&state, &in, &reason, &over);
}

int main(void)
{
    const uint32_t P = RADIO_DECIDE_EVERY_S;
    radio_auto_init(&state, 0);
    CHECK(step(10, true, 1000, 900, 900) == RADIO_KEEP && !over);  // not yet time
    CHECK(step(P, true, 100, 900, 900) == RADIO_KEEP && over);     // too little traffic
    CHECK(step(2 * P, true, 1000, 600, 0) == RADIO_GO_THREAD);
    // Four quiet periods in a row are needed to go back.
    CHECK(step(3 * P, true, 1000, 0, 0) == RADIO_KEEP);
    CHECK(step(4 * P, true, 1000, 0, 0) == RADIO_KEEP);
    CHECK(step(5 * P, true, 1000, 0, 0) == RADIO_KEEP);
    CHECK(step(6 * P, true, 1000, 0, 150) == RADIO_KEEP);  // one noisy period starts again
    for (int i = 7; i < 10; i++) {
        CHECK(step(i * P, true, 1000, 0, 0) == RADIO_KEEP);
    }
    CHECK(step(10 * P, true, 1000, 0, 0) == RADIO_GO_BALANCED);

    // Losses with a healthy Wi-Fi switch; Wi-Fi trouble switches back at once.
    CHECK(step(11 * P, true, 1000, 0, 300) == RADIO_GO_THREAD);
    CHECK(step(11 * P + 10, false, 0, 0, 0) == RADIO_GO_BALANCED);
    // Rapid on and off must not flip the mode again.
    uint32_t lost_at = 11 * P + 10;
    for (uint32_t t = lost_at + 10; t < lost_at + RADIO_BLOCK_S; t += 10) {
        CHECK(step(t, (t / 10) % 2, 100000, 900, 900) == RADIO_KEEP);
    }
    CHECK(step(lost_at + RADIO_BLOCK_S + P, true, 1000, 900, 0) == RADIO_GO_THREAD);

    radio_test_side_t a = {.sent = 300, .received = 270}, b = {.sent = 300, .received = 297};
    CHECK(radio_test_verdict(&a, &b) == RADIO_TEST_THREAD_BETTER);
    CHECK(radio_test_verdict(&b, &a) == RADIO_TEST_BALANCED_BETTER);
    a.received = 296;
    CHECK(radio_test_verdict(&a, &b) == RADIO_TEST_NO_DIFFERENCE);
    a.sent = 10;
    a.received = 0;
    CHECK(radio_test_verdict(&a, &b) == RADIO_TEST_NO_DIFFERENCE);  // too little data

    CHECK(radio_overlaps_wifi(1, 11) && radio_overlaps_wifi(1, 14) && !radio_overlaps_wifi(1, 15));
    CHECK(radio_overlaps_wifi(13, 25) && !radio_overlaps_wifi(13, 15));
    CHECK(!radio_overlaps_wifi(0, 15));
    int8_t rssi[16];
    memset(rssi, -90, sizeof(rssi));
    rssi[20 - 11] = -100;
    CHECK(radio_best_channel(rssi, 0) == 20);
    CHECK(!radio_overlaps_wifi(6, radio_best_channel(rssi, 6)) || radio_best_channel(rssi, 6) == 20);
    memset(rssi, -90, sizeof(rssi));
    CHECK(!radio_overlaps_wifi(1, radio_best_channel(rssi, 1)));
    CHECK(!radio_overlaps_wifi(11, radio_best_channel(rssi, 11)));
    for (int wifi = 1; wifi <= 13; wifi++) {
        int channel = radio_default_channel(wifi);
        CHECK(channel == 25 || channel == 20 || channel == 15);
        CHECK(!radio_overlaps_wifi(wifi, channel));
    }
    CHECK(radio_default_channel(1) == 25);
    CHECK(radio_default_channel(13) == 20);
    return TEST_DONE();
}
