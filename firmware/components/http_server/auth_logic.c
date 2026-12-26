// SPDX-License-Identifier: MPL-2.0
#include "auth_logic.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

auth_session_t *auth_session_add(auth_sessions_t *all, const char *id, const char *csrf, uint32_t now_s)
{
    auth_session_t *slot = &all->sessions[0];
    for (int i = 0; i < AUTH_SESSIONS; i++) {
        auth_session_t *s = &all->sessions[i];
        if (!s->used) {
            slot = s;
            break;
        }
        if (s->seen_s < slot->seen_s) {
            slot = s;
        }
    }
    slot->used = true;
    snprintf(slot->id, sizeof(slot->id), "%s", id);
    snprintf(slot->csrf, sizeof(slot->csrf), "%s", csrf);
    slot->seen_s = now_s;
    return slot;
}

auth_session_t *auth_session_find(auth_sessions_t *all, const char *id, uint32_t now_s)
{
    if (strlen(id) != AUTH_ID_LEN) {
        return NULL;
    }
    for (int i = 0; i < AUTH_SESSIONS; i++) {
        auth_session_t *s = &all->sessions[i];
        if (s->used && auth_equal(s->id, id, AUTH_ID_LEN)) {
            if (now_s - s->seen_s > AUTH_SESSION_IDLE_S) {
                s->used = false;
                return NULL;
            }
            s->seen_s = now_s;
            return s;
        }
    }
    return NULL;
}

void auth_sessions_clear(auth_sessions_t *all)
{
    memset(all, 0, sizeof(*all));
}

uint32_t auth_limit_wait(const auth_limit_t *limit, uint32_t now_s)
{
    return limit->locked_until_s > now_s ? limit->locked_until_s - now_s : 0;
}

void auth_limit_failed(auth_limit_t *limit, uint32_t now_s)
{
    if (limit->failures < 1000) {
        limit->failures++;
    }
    // Five free tries, then 5, 10, 20 ... seconds up to 15 minutes.
    if (limit->failures >= 5) {
        uint32_t step = limit->failures - 5;
        uint32_t wait = step > 8 ? 900 : 5u << step;
        limit->locked_until_s = now_s + (wait > 900 ? 900 : wait);
    }
}

void auth_limit_ok(auth_limit_t *limit)
{
    limit->failures = 0;
    limit->locked_until_s = 0;
}

bool auth_equal(const void *a, const void *b, size_t length)
{
    const volatile uint8_t *x = a, *y = b;
    uint8_t diff = 0;
    for (size_t i = 0; i < length; i++) {
        diff |= x[i] ^ y[i];
    }
    return diff == 0;
}

static bool is_ipv4(const char *s, size_t n)
{
    int dots = 0, digits = 0, value = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] >= '0' && s[i] <= '9') {
            value = value * 10 + (s[i] - '0');
            if (++digits > 3 || value > 255) {
                return false;
            }
        } else if (s[i] == '.' && digits) {
            dots++;
            digits = value = 0;
        } else {
            return false;
        }
    }
    return dots == 3 && digits;
}

static bool name_is(const char *host, size_t n, const char *name, const char *suffix)
{
    size_t a = strlen(name), b = strlen(suffix);
    return a > 0 && n == a + b && strncasecmp(host, name, a) == 0 && strncasecmp(host + a, suffix, b) == 0;
}

bool auth_host_allowed(const char *host, const char *hostname, const char *extra_host)
{
    if (!host || !host[0]) {
        return false;
    }
    if (host[0] == '[') {  // IPv6 address
        const char *end = strchr(host, ']');
        if (!end || (end[1] != 0 && end[1] != ':')) {
            return false;
        }
        for (const char *p = host + 1; p < end; p++) {
            if (!strchr("0123456789abcdefABCDEF:.%", *p)) {
                return false;
            }
        }
        return end > host + 1;
    }
    size_t n = strcspn(host, ":");
    if (host[n] == ':' && host[n + 1 + strspn(host + n + 1, "0123456789")] != 0) {
        return false;
    }
    if (n > 0 && host[n - 1] == '.') {
        n--;
    }
    return is_ipv4(host, n) || name_is(host, n, hostname, "") || name_is(host, n, hostname, ".local") ||
           name_is(host, n, hostname, ".home.arpa") || (extra_host && name_is(host, n, extra_host, ""));
}

static int base64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool auth_token_from_header(const char *header, char *token, size_t size)
{
    if (strncasecmp(header, "Bearer ", 7) == 0) {
        size_t n = strlen(header + 7);
        if (n == 0 || n >= size) {
            return false;
        }
        memcpy(token, header + 7, n + 1);
        return true;
    }
    if (strncasecmp(header, "Basic ", 6) != 0) {
        return false;
    }
    char plain[160];
    size_t n = 0;
    uint32_t bits = 0, have = 0;
    for (const char *p = header + 6; *p && *p != '='; p++) {
        int v = base64_value(*p);
        if (v < 0 || n + 1 >= sizeof(plain)) {
            return false;
        }
        bits = bits << 6 | (uint32_t)v;
        have += 6;
        if (have >= 8) {
            have -= 8;
            plain[n++] = (char)(bits >> have);
        }
    }
    plain[n] = 0;
    const char *colon = strchr(plain, ':');
    if (!colon || colon[1] == 0 || strlen(colon + 1) >= size) {
        return false;
    }
    strcpy(token, colon + 1);
    return true;
}

bool auth_cookie_value(const char *header, const char *name, char *value, size_t size)
{
    size_t name_len = strlen(name);
    for (const char *p = header; *p;) {
        while (*p == ' ' || *p == ';') {
            p++;
        }
        size_t part = strcspn(p, ";");
        if (part > name_len && strncmp(p, name, name_len) == 0 && p[name_len] == '=') {
            size_t n = part - name_len - 1;
            if (n >= size) {
                return false;
            }
            memcpy(value, p + name_len + 1, n);
            value[n] = 0;
            return true;
        }
        p += part;
    }
    return false;
}
