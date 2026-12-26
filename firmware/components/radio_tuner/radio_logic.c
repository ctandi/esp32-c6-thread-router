// SPDX-License-Identifier: MPL-2.0
#include "radio_logic.h"

#include <stdlib.h>

void radio_auto_init(radio_auto_t *s, uint32_t now_s)
{
    *s = (radio_auto_t){.next_decision_s = now_s + RADIO_DECIDE_EVERY_S};
}

radio_action_t radio_auto_step(radio_auto_t *s, const radio_auto_input_t *in, const char **reason, bool *period_over)
{
    *period_over = false;
    // Wi-Fi trouble cannot wait for the next decision.
    if (s->prefer_thread && !in->wifi_ok) {
        s->prefer_thread = false;
        s->quiet = 0;
        s->blocked_until_s = in->now_s + RADIO_BLOCK_S;
        *reason = "Wi-Fi had trouble, so it gets its share back for six hours.";
        return RADIO_GO_BALANCED;
    }
    if (in->now_s < s->next_decision_s) {
        return RADIO_KEEP;
    }
    s->next_decision_s = in->now_s + RADIO_DECIDE_EVERY_S;
    *period_over = true;
    if (in->attempts < RADIO_MIN_ATTEMPTS) {
        return RADIO_KEEP;  // too little traffic to judge
    }
    if (!s->prefer_thread) {
        if (in->now_s < s->blocked_until_s) {
            return RADIO_KEEP;
        }
        if (in->interrupted > 500) {
            *reason = "Wi-Fi interrupted more than 5 % of the Thread transmissions.";
        } else if (in->lost > 200 && in->wifi_ok) {
            *reason = "More than 2 % of the Thread messages were lost.";
        } else {
            return RADIO_KEEP;
        }
        s->prefer_thread = true;
        s->quiet = 0;
        return RADIO_GO_THREAD;
    }
    if (in->interrupted < 100 && in->lost < 100) {
        if (++s->quiet >= RADIO_QUIET_PERIODS) {
            s->prefer_thread = false;
            s->quiet = 0;
            *reason = "Thread has been quiet for an hour, back to balanced.";
            return RADIO_GO_BALANCED;
        }
    } else {
        s->quiet = 0;
    }
    return RADIO_KEEP;
}

radio_verdict_t radio_test_verdict(const radio_test_side_t *a, const radio_test_side_t *b)
{
    if (a->sent < 30 || b->sent < 30) {
        return RADIO_TEST_NO_DIFFERENCE;
    }
    double loss_a = 1.0 - (double)a->received / a->sent;
    double loss_b = 1.0 - (double)b->received / b->sent;
    double diff = loss_a - loss_b;
    double variance = loss_a * (1 - loss_a) / a->sent + loss_b * (1 - loss_b) / b->sent;
    // Two standard errors, compared without a square root.
    if (diff < 0.01 && diff > -0.01) {
        return RADIO_TEST_NO_DIFFERENCE;
    }
    if (diff * diff <= 4 * variance) {
        return RADIO_TEST_NO_DIFFERENCE;
    }
    return diff > 0 ? RADIO_TEST_THREAD_BETTER : RADIO_TEST_BALANCED_BETTER;
}

bool radio_overlaps_wifi(int wifi_channel, int thread_channel)
{
    if (wifi_channel < 1 || wifi_channel > 14) {
        return false;
    }
    int wifi_mhz = wifi_channel == 14 ? 2484 : 2407 + 5 * wifi_channel;
    int thread_mhz = 2405 + 5 * (thread_channel - 11);
    return abs(wifi_mhz - thread_mhz) <= 11;
}

int radio_best_channel(const int8_t rssi[16], int wifi_channel)
{
    int best = 15, best_score = 1000;
    for (int i = 0; i < 16; i++) {
        int channel = 11 + i;
        int score = rssi[i] == -128 ? -60 : rssi[i];
        if (radio_overlaps_wifi(wifi_channel, channel)) {
            score += 30;
        }
        // Some Thread devices send with less power on channel 26.
        if (channel == 26) {
            score += 6;
        }
        if (score < best_score) {
            best_score = score;
            best = channel;
        }
    }
    return best;
}

int radio_default_channel(int wifi_channel)
{
    // These three lie between the Wi-Fi channels 1, 6 and 11 that most neighbours use.
    static const int GOOD[] = {25, 20, 15};
    for (int i = 0; i < 3; i++) {
        if (!radio_overlaps_wifi(wifi_channel, GOOD[i])) {
            return GOOD[i];
        }
    }
    return 25;
}
