// SPDX-License-Identifier: MPL-2.0
// sources: components/http_server/auth_logic.c
#include "auth_logic.h"
#include "test.h"

static void make(char *id, char c)
{
    memset(id, c, AUTH_ID_LEN);
    id[AUTH_ID_LEN] = 0;
}

static void test_sessions(void)
{
    static auth_sessions_t all;
    char ids[AUTH_SESSIONS + 1][AUTH_ID_LEN + 1], csrf[AUTH_ID_LEN + 1];
    make(csrf, 'c');
    CHECK(auth_session_find(&all, "", 0) == NULL);
    for (int i = 0; i <= AUTH_SESSIONS; i++) {
        make(ids[i], (char)('a' + i));
        auth_session_add(&all, ids[i], csrf, 100 + i);
    }
    CHECK(auth_session_find(&all, ids[0], 200) == NULL);  // the oldest was replaced
    CHECK(auth_session_find(&all, ids[1], 200) != NULL);
    CHECK(auth_session_find(&all, ids[1], 200 + AUTH_SESSION_IDLE_S + 1) == NULL);
    CHECK(auth_session_find(&all, ids[2], 300) != NULL);
    auth_sessions_clear(&all);
    CHECK(auth_session_find(&all, ids[2], 300) == NULL);
}

static void test_limit(void)
{
    auth_limit_t limit = {0};
    for (int i = 0; i < 4; i++) {
        auth_limit_failed(&limit, 100);
        CHECK(auth_limit_wait(&limit, 100) == 0);
    }
    auth_limit_failed(&limit, 100);
    CHECK(auth_limit_wait(&limit, 100) == 5);
    CHECK(auth_limit_wait(&limit, 105) == 0);
    for (int i = 0; i < 2000; i++) {
        auth_limit_failed(&limit, 100);
        CHECK(auth_limit_wait(&limit, 100) <= 900);
    }
    CHECK(auth_limit_wait(&limit, 100) == 900);
    auth_limit_ok(&limit);
    CHECK(auth_limit_wait(&limit, 100) == 0);
}

static void test_host(void)
{
    const char *me = "thread-router-ab12";
    CHECK(auth_host_allowed("192.168.1.5", me, ""));
    CHECK(auth_host_allowed("192.168.1.5:80", me, ""));
    CHECK(auth_host_allowed("[fd00::1]:80", me, ""));
    CHECK(auth_host_allowed("Thread-Router-AB12.local", me, ""));
    CHECK(auth_host_allowed("thread-router-ab12.local.:80", me, ""));
    CHECK(auth_host_allowed("thread-router-ab12", me, ""));
    CHECK(auth_host_allowed("router.example.net", me, "router.example.net"));
    CHECK(!auth_host_allowed("evil.example.com", me, ""));
    CHECK(!auth_host_allowed("thread-router-ab12.local.evil.com", me, ""));
    CHECK(!auth_host_allowed("192.168.1.5.evil.com", me, ""));
    CHECK(!auth_host_allowed("999.1.1.1", me, ""));
    CHECK(!auth_host_allowed("192.168.1.5:80@evil", me, ""));
    CHECK(!auth_host_allowed("[evil.com]", me, ""));
    CHECK(!auth_host_allowed("", me, ""));
    CHECK(!auth_host_allowed(NULL, me, ""));
}

static void test_headers(void)
{
    char token[65];
    CHECK(auth_token_from_header("Bearer abc123", token, sizeof(token)));
    CHECK_STR(token, "abc123");
    CHECK(auth_token_from_header("Basic aGE6c2VjcmV0", token, sizeof(token)));  // ha:secret
    CHECK_STR(token, "secret");
    CHECK(!auth_token_from_header("Basic ???", token, sizeof(token)));
    CHECK(!auth_token_from_header("Basic aGE=", token, sizeof(token)));  // no password
    CHECK(!auth_token_from_header("Digest x", token, sizeof(token)));
    CHECK(!auth_token_from_header("Bearer 0123456789", token, 5));
    char long_header[600];
    memset(long_header, 'A', sizeof(long_header));
    memcpy(long_header, "Basic ", 6);
    long_header[sizeof(long_header) - 1] = 0;
    CHECK(!auth_token_from_header(long_header, token, sizeof(token)));

    char value[40];
    CHECK(auth_cookie_value("a=1; session=xyz; b=2", "session", value, sizeof(value)));
    CHECK_STR(value, "xyz");
    CHECK(!auth_cookie_value("mysession=xyz", "session", value, sizeof(value)));
    CHECK(!auth_cookie_value("session=0123456789", "session", value, 5));
}

int main(void)
{
    test_sessions();
    test_limit();
    test_host();
    test_headers();
    return TEST_DONE();
}
