// SPDX-License-Identifier: MPL-2.0
#include "auth.h"

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "mbedtls/md.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/sha256.h"
#include "hex.h"
#include "settings.h"

#define SALT_LEN 16
#define HASH_LEN 32
#define PBKDF2_ROUNDS 10000

typedef struct {
    uint8_t salt[SALT_LEN];
    uint8_t hash[HASH_LEN];
} password_t;

static SemaphoreHandle_t s_lock;
static auth_sessions_t s_sessions;
static auth_limit_t s_limit;

static uint32_t now_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

void auth_init(void)
{
    s_lock = xSemaphoreCreateMutex();
}

static bool load_password(password_t *p)
{
    size_t len = sizeof(*p);
    return settings_get_blob("admin", p, &len) == ESP_OK && len == sizeof(*p);
}

bool auth_password_is_set(void)
{
    password_t p;
    return load_password(&p);
}

static bool derive(const char *password, const uint8_t *salt, uint8_t *hash)
{
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const unsigned char *)password, strlen(password), salt,
                                         SALT_LEN, PBKDF2_ROUNDS, HASH_LEN, hash) == 0;
}

esp_err_t auth_set_password(const char *password)
{
    size_t n = strlen(password);
    if (n < AUTH_PASSWORD_MIN || n > AUTH_PASSWORD_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    password_t p;
    esp_fill_random(p.salt, sizeof(p.salt));
    if (!derive(password, p.salt, p.hash)) {
        return ESP_FAIL;
    }
    return settings_set_blob("admin", &p, sizeof(p));
}

bool auth_check_password(const char *password, uint32_t *wait_s)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *wait_s = auth_limit_wait(&s_limit, now_s());
    bool ok = false;
    if (*wait_s == 0) {
        password_t p;
        uint8_t hash[HASH_LEN];
        ok = strlen(password) <= AUTH_PASSWORD_MAX && load_password(&p) && derive(password, p.salt, hash) &&
             auth_equal(hash, p.hash, HASH_LEN);
        if (ok) {
            auth_limit_ok(&s_limit);
        } else {
            auth_limit_failed(&s_limit, now_s());
            *wait_s = auth_limit_wait(&s_limit, now_s());
        }
    }
    xSemaphoreGive(s_lock);
    return ok;
}

static void random_hex(char *out, size_t characters)
{
    uint8_t bytes[AUTH_TOKEN_LEN / 2];
    esp_fill_random(bytes, characters / 2);
    hex_encode(bytes, characters / 2, out);
}

void auth_session_create(char *id, char *csrf)
{
    random_hex(id, AUTH_ID_LEN);
    random_hex(csrf, AUTH_ID_LEN);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    auth_session_add(&s_sessions, id, csrf, now_s());
    xSemaphoreGive(s_lock);
}

auth_session_t *auth_session_get(const char *id)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    auth_session_t *s = auth_session_find(&s_sessions, id, now_s());
    xSemaphoreGive(s_lock);
    return s;
}

void auth_session_end(const char *id)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    auth_session_t *s = auth_session_find(&s_sessions, id, now_s());
    if (s) {
        s->used = false;
    }
    xSemaphoreGive(s_lock);
}

void auth_session_end_all(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    auth_sessions_clear(&s_sessions);
    xSemaphoreGive(s_lock);
}

bool auth_token_name_valid(const char *name)
{
    return strcmp(name, AUTH_TOKEN_INTEGRATION) == 0 || strcmp(name, AUTH_TOKEN_OTBR) == 0;
}

static const char *token_key(const char *name)
{
    return strcmp(name, AUTH_TOKEN_OTBR) == 0 ? "tok_otbr" : "tok_integ";
}

static void token_hash(const char *token, uint8_t hash[HASH_LEN])
{
    mbedtls_sha256((const unsigned char *)token, strlen(token), hash, 0);
}

esp_err_t auth_token_create(const char *name, char token[AUTH_TOKEN_LEN + 1])
{
    if (!auth_token_name_valid(name)) {
        return ESP_ERR_INVALID_ARG;
    }
    random_hex(token, AUTH_TOKEN_LEN);
    uint8_t hash[HASH_LEN];
    token_hash(token, hash);
    return settings_set_blob(token_key(name), hash, sizeof(hash));
}

esp_err_t auth_token_revoke(const char *name)
{
    return auth_token_name_valid(name) ? settings_erase_key(token_key(name)) : ESP_ERR_INVALID_ARG;
}

static bool load_token(const char *name, uint8_t hash[HASH_LEN])
{
    size_t len = HASH_LEN;
    return settings_get_blob(token_key(name), hash, &len) == ESP_OK && len == HASH_LEN;
}

bool auth_token_exists(const char *name)
{
    uint8_t hash[HASH_LEN];
    return load_token(name, hash);
}

bool auth_token_matches(const char *name, const char *token)
{
    uint8_t stored[HASH_LEN], given[HASH_LEN];
    if (!load_token(name, stored)) {
        return false;
    }
    token_hash(token, given);
    return auth_equal(stored, given, HASH_LEN);
}

bool auth_token_prove(const char *name, const uint8_t *message, size_t length, uint8_t proof[32])
{
    uint8_t key[HASH_LEN];
    return load_token(name, key) &&
           mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, sizeof(key), message, length, proof) == 0;
}
