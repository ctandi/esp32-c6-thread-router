// SPDX-License-Identifier: MPL-2.0
// The parts of the login protection that need no hardware. Tested on a PC.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AUTH_SESSIONS 4
#define AUTH_SESSION_IDLE_S (12 * 60 * 60)
#define AUTH_ID_LEN 32  // hex characters
#define AUTH_PASSWORD_MIN 8
#define AUTH_PASSWORD_MAX 64
// The first password can only be set this long after start.
#define AUTH_SETUP_WINDOW_S (30 * 60)

typedef struct {
    bool used;
    char id[AUTH_ID_LEN + 1];
    char csrf[AUTH_ID_LEN + 1];
    uint32_t seen_s;
} auth_session_t;

typedef struct {
    auth_session_t sessions[AUTH_SESSIONS];
} auth_sessions_t;

typedef struct {
    uint32_t failures;
    uint32_t locked_until_s;
} auth_limit_t;

// Stores a new session, replacing the one unused for the longest time.
auth_session_t *auth_session_add(auth_sessions_t *all, const char *id, const char *csrf, uint32_t now_s);
auth_session_t *auth_session_find(auth_sessions_t *all, const char *id, uint32_t now_s);
void auth_sessions_clear(auth_sessions_t *all);

// Seconds to wait before another password try; 0 means try now.
uint32_t auth_limit_wait(const auth_limit_t *limit, uint32_t now_s);
void auth_limit_failed(auth_limit_t *limit, uint32_t now_s);
void auth_limit_ok(auth_limit_t *limit);

// Compares secrets without leaking through timing how much matched.
bool auth_equal(const void *a, const void *b, size_t length);
// Accepts IP addresses and the router's own names. Stops web pages elsewhere
// from reaching the router through a name they control (DNS rebinding).
bool auth_host_allowed(const char *host, const char *hostname, const char *extra_host);
// Reads "Bearer TOKEN" or "Basic base64(user:TOKEN)".
bool auth_token_from_header(const char *header, char *token, size_t size);
// Reads one value out of a Cookie header.
bool auth_cookie_value(const char *header, const char *name, char *value, size_t size);
