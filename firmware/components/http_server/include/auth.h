// SPDX-License-Identifier: MPL-2.0
// Password, sessions and tokens. Only hashes are stored.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "auth_logic.h"

#define AUTH_TOKEN_LEN 64  // hex characters
#define AUTH_TOKEN_INTEGRATION "integration"
#define AUTH_TOKEN_OTBR "otbr"

void auth_init(void);
bool auth_password_is_set(void);
esp_err_t auth_set_password(const char *password);
// Returns false for a wrong password or while locked; *wait_s then says how long.
bool auth_check_password(const char *password, uint32_t *wait_s);

// Starts a browser session. id and csrf get AUTH_ID_LEN characters.
void auth_session_create(char *id, char *csrf);
auth_session_t *auth_session_get(const char *id);
void auth_session_end(const char *id);
void auth_session_end_all(void);

bool auth_token_name_valid(const char *name);
// Creates a new token, replacing an older one of the same name.
esp_err_t auth_token_create(const char *name, char token[AUTH_TOKEN_LEN + 1]);
esp_err_t auth_token_revoke(const char *name);
bool auth_token_exists(const char *name);
bool auth_token_matches(const char *name, const char *token);
// HMAC of a message, keyed with the stored hash of a token. Shows that this router holds the
// token's hash without the token being sent. False if there is no such token.
bool auth_token_prove(const char *name, const uint8_t *message, size_t length, uint8_t proof[32]);
