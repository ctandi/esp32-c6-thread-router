// SPDX-License-Identifier: MPL-2.0
// The web server: page files, the local API and the login in front of them.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"
#include "esp_http_server.h"

typedef enum {
    AUTH_PUBLIC,          // anyone on the network
    AUTH_ANY,             // browser session or integration token
    AUTH_OWNER,           // browser session only
    AUTH_OTBR,            // browser session or the token for Home Assistant's Thread setup
    AUTH_SETUP_OR_OWNER,  // open only while the setup hotspot is on
} auth_level_t;

typedef struct {
    httpd_method_t method;
    const char *path;  // a final "*" matches the rest
    auth_level_t auth;
    esp_err_t (*handler)(httpd_req_t *req);
} route_t;

typedef struct {
    const char *hostname;
    const char *device_id;  // last six hex digits of the address
    bool setup_mode;        // hotspot is on, Thread is off
} http_server_config_t;

esp_err_t http_server_start(const http_server_config_t *config);
void http_server_add_routes(const route_t *routes, size_t count);
const http_server_config_t *http_server_config(void);
// An extra name the router accepts in the address bar, from the settings.
void http_server_set_extra_host(const char *host);
// True once the server answers requests.
bool http_server_running(void);
// True if the Home Assistant integration asked for data recently.
bool http_server_integration_active(void);

// Registers the routes of the local API (/router/v1/...).
void api_register(void);

// --- helpers for handlers ---
// The router's own address this request came in on: 4 or 16 bytes, 0 if unknown.
size_t api_local_address(httpd_req_t *req, uint8_t address[16]);
// True if the setup hotspot is on and the request came through it, not through the home network.
bool api_from_hotspot(httpd_req_t *req);
// The security headers, for handlers that send their answer in pieces.
void api_security_headers(httpd_req_t *req);
esp_err_t api_send(httpd_req_t *req, int status, const char *json);
esp_err_t api_send_error(httpd_req_t *req, int status, const char *message);
esp_err_t api_send_ok(httpd_req_t *req);
// Reads the request body into new memory (free it). NULL if missing or too long;
// an error answer has then been sent.
char *api_read_body(httpd_req_t *req, size_t max, size_t *length);
// Same for a JSON body; only Content-Type application/json is accepted.
cJSON *api_read_json(httpd_req_t *req);
// The text of a member, or NULL.
const char *api_string(const cJSON *object, const char *name);
