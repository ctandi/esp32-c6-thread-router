// SPDX-License-Identifier: MPL-2.0
// sources: components/diagnostics/diag_logic.c
#include "diag_logic.h"
#include "test.h"

static void test_rates(void)
{
    diag_sample_t a = {0}, b = {.unicast = 200, .attempts = 250, .lost = 5, .retries = 50, .interrupted = 10,
                                .no_access = 35, .received = 99, .damaged = 1};
    diag_rates_t r;
    diag_rates_between(&a, &b, &r);
    CHECK(r.attempts == 250 && r.lost == 250 && r.retries == 2500);
    CHECK(r.interrupted == 400 && r.busy == 1000 && r.damaged == 100);

    // Counters that wrap around give the same result.
    diag_sample_t c = {.unicast = UINT32_MAX - 49, .attempts = UINT32_MAX - 9, .lost = UINT32_MAX};
    diag_sample_t d = {.unicast = 50, .attempts = 90, .lost = 4};
    diag_rates_between(&c, &d, &r);
    CHECK(r.attempts == 100 && r.lost == 500);

    // A reset counter gives zero, not nonsense.
    diag_rates_between(&b, &a, &r);
    CHECK(r.attempts == 0 && r.lost == 0);

    // More interruptions than failures must not go below zero.
    diag_sample_t e = {.attempts = 10, .interrupted = 5, .no_access = 2};
    diag_rates_between(&a, &e, &r);
    CHECK(r.busy == 0 && r.interrupted == 5000);
}

static void test_window_and_history(void)
{
    static diag_window_t w;
    static diag_history_t h;
    diag_rates_t r, hours[DIAG_HISTORY_HOURS];
    diag_window_rates(&w, &r);
    CHECK(r.attempts == 0);
    diag_sample_t s = {0};
    for (int i = 0; i < 100; i++) {
        s.attempts += 10;
        s.unicast += 10;
        diag_window_add(&w, &s);
    }
    diag_window_rates(&w, &r);
    CHECK(r.attempts == 10 * (DIAG_WINDOW_SAMPLES - 1));  // only the last five minutes

    for (int i = 0; i <= 360 * 26; i++) {
        s.attempts += 1;
        diag_history_add(&h, &s);
    }
    CHECK(diag_history_get(&h, hours, DIAG_HISTORY_HOURS) == DIAG_HISTORY_HOURS);
    CHECK(hours[0].attempts == 360 && hours[DIAG_HISTORY_HOURS - 1].attempts == 360);
}

static void test_health(void)
{
    const char *reason;
    health_input_t in = {.thread_on = true, .thread_joined = true, .has_network = true, .wifi_connected = true,
                         .free_memory = 100000, .rates = {.attempts = 1000}};
    CHECK(diag_health(&in, &reason) == HEALTH_GOOD);
    in.rates.lost = 300;
    CHECK(diag_health(&in, &reason) == HEALTH_FAIR);
    in.rates.lost = 1500;
    CHECK(diag_health(&in, &reason) == HEALTH_POOR);
    in.rates.attempts = 5;  // too little traffic to judge
    CHECK(diag_health(&in, &reason) == HEALTH_GOOD);
    CHECK(strstr(reason, "Little") != NULL);
    in.wifi_weak = true;
    CHECK(diag_health(&in, &reason) == HEALTH_FAIR);
    in.wifi_connected = false;
    CHECK(diag_health(&in, &reason) == HEALTH_POOR);
    CHECK_STR(diag_health_name(HEALTH_FAIR), "Fair");
}

static void test_signal(void)
{
    diag_signal_t s = {0};
    CHECK(!diag_signal_weak(&s, true, -60));
    // Readings that jump around the limit must not flip the result back and forth.
    int changes = 0;
    bool weak = false;
    for (int i = 0; i < 600; i++) {
        bool now = diag_signal_weak(&s, true, i % 2 ? -70 : -81);
        changes += now != weak;
        weak = now;
    }
    CHECK(changes == 1 && weak);
    // A little better is not enough, clearly better is.
    for (int i = 0; i < 100; i++) {
        weak = diag_signal_weak(&s, true, -74);
    }
    CHECK(weak);
    for (int i = 0; i < 100; i++) {
        weak = diag_signal_weak(&s, true, -65);
    }
    CHECK(!weak);
    // After a lost connection the average starts again.
    CHECK(!diag_signal_weak(&s, false, 0));
    CHECK(diag_signal_weak(&s, true, -90));
}

int main(void)
{
    test_rates();
    test_window_and_history();
    test_health();
    test_signal();
    return TEST_DONE();
}
