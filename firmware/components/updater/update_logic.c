// SPDX-License-Identifier: MPL-2.0
#include "update_logic.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned major, minor, patch, pre;
    char label[12];  // empty for a normal release
} version_t;

static bool parse(const char *s, version_t *v)
{
    memset(v, 0, sizeof(*v));
    int used = 0;
    if (sscanf(s, "%u.%u.%u%n", &v->major, &v->minor, &v->patch, &used) != 3) {
        return false;
    }
    s += used;
    if (*s == 0) {
        return true;
    }
    int more = 0;
    if (sscanf(s, "-%11[a-z].%u%n", v->label, &v->pre, &more) != 2) {
        return false;
    }
    return s[more] == 0;
}

bool version_is_valid(const char *version)
{
    version_t v;
    return parse(version, &v);
}

static int sign(long long x)
{
    return x < 0 ? -1 : x > 0;
}

int version_compare(const char *a, const char *b)
{
    version_t x, y;
    if (!parse(a, &x) || !parse(b, &y)) {
        return 0;
    }
    if (x.major != y.major) return sign((long long)x.major - y.major);
    if (x.minor != y.minor) return sign((long long)x.minor - y.minor);
    if (x.patch != y.patch) return sign((long long)x.patch - y.patch);
    // A release is newer than its own test versions.
    if (!x.label[0] || !y.label[0]) {
        return sign((!x.label[0]) - (!y.label[0]));
    }
    int labels = strcmp(x.label, y.label);
    return labels ? sign(labels) : sign((long long)x.pre - y.pre);
}

selftest_result_t selftest_step(const selftest_input_t *in)
{
    if (in->web_ok && in->wifi_connected && (!in->has_network || in->thread_ok)) {
        return SELFTEST_ACCEPT;
    }
    if (in->elapsed_s < SELFTEST_LIMIT_S) {
        return SELFTEST_WAIT;
    }
    // Without Wi-Fi it may be the home network that is down, not the firmware.
    // Running this long without a crash then counts as success.
    return in->wifi_connected ? SELFTEST_ROLLBACK : SELFTEST_ACCEPT;
}
