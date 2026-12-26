// SPDX-License-Identifier: MPL-2.0
#include "http_server.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "auth.h"
#include "web_assets.h"

static const char *TAG = "http";

#define ROUTE_TABLES 4

static httpd_handle_t s_server;
static http_server_config_t s_config;
static struct {
    const route_t *routes;
    size_t count;
} s_tables[ROUTE_TABLES];
static size_t s_table_count;
static int64_t s_integration_seen_us;
static char s_extra_host[64];

static const char *status_text(int status)
{
    switch (status) {
    case 200: return "200 OK";
    case 201: return "201 Created";
    case 202: return "202 Accepted";
    case 204: return "204 No Content";
    case 302: return "302 Found";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 405: return "405 Method Not Allowed";
    case 409: return "409 Conflict";
    case 412: return "412 Precondition Failed";
    case 413: return "413 Content Too Large";
    case 415: return "415 Unsupported Media Type";
    case 421: return "421 Misdirected Request";
    case 429: return "429 Too Many Requests";
    case 503: return "503 Service Unavailable";
    default: return "500 Internal Server Error";
    }
}

void api_security_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(req, "Content-Security-Policy", "default-src 'self'; frame-ancestors 'none'; base-uri 'none'");
}

esp_err_t api_send(httpd_req_t *req, int status, const char *json)
{
    api_security_headers(req);
    httpd_resp_set_status(req, status_text(status));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json, json ? HTTPD_RESP_USE_STRLEN : 0);
}

esp_err_t api_send_error(httpd_req_t *req, int status, const char *message)
{
    char body[200];
    // Messages are fixed texts from the firmware and need no escaping.
    snprintf(body, sizeof(body), "{\"error\":\"%s\"}", message);
    return api_send(req, status, body);
}

esp_err_t api_send_ok(httpd_req_t *req)
{
    return api_send(req, 200, "{\"ok\":true}");
}

char *api_read_body(httpd_req_t *req, size_t max, size_t *length)
{
    if (req->content_len == 0) {
        api_send_error(req, 400, "The request has no content.");
        return NULL;
    }
    if (req->content_len > max) {
        api_send_error(req, 413, "The request is too large.");
        return NULL;
    }
    char *body = malloc(req->content_len + 1);
    if (!body) {
        api_send_error(req, 503, "Out of memory.");
        return NULL;
    }
    size_t got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n <= 0) {
            free(body);
            return NULL;
        }
        got += n;
    }
    body[got] = 0;
    if (length) {
        *length = got;
    }
    return body;
}

static bool header(httpd_req_t *req, const char *name, char *value, size_t size)
{
    return httpd_req_get_hdr_value_str(req, name, value, size) == ESP_OK;
}

cJSON *api_read_json(httpd_req_t *req)
{
    char type[40] = "";
    header(req, "Content-Type", type, sizeof(type));
    // Other web sites cannot send this type without asking the router first.
    if (strncmp(type, "application/json", 16) != 0) {
        api_send_error(req, 415, "Send the request as application/json.");
        return NULL;
    }
    char *body = api_read_body(req, 6144, NULL);
    if (!body) {
        return NULL;
    }
    cJSON *json = cJSON_Parse(body);
    free(body);
    if (!cJSON_IsObject(json)) {
        cJSON_Delete(json);
        api_send_error(req, 400, "The request is not valid JSON.");
        return NULL;
    }
    return json;
}

const char *api_string(const cJSON *object, const char *name)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsString(item) ? item->valuestring : NULL;
}

size_t api_local_address(httpd_req_t *req, uint8_t address[16])
{
    struct sockaddr_in6 local;
    socklen_t length = sizeof(local);
    if (getsockname(httpd_req_to_sockfd(req), (struct sockaddr *)&local, &length) != 0) {
        return 0;
    }
    if (local.sin6_family == AF_INET) {
        memcpy(address, &((struct sockaddr_in *)&local)->sin_addr, 4);
        return 4;
    }
    const uint8_t *bytes = (const uint8_t *)&local.sin6_addr;
    static const uint8_t MAPPED[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};  // IPv4 inside IPv6
    if (memcmp(bytes, MAPPED, sizeof(MAPPED)) == 0) {
        memcpy(address, bytes + 12, 4);
        return 4;
    }
    memcpy(address, bytes, 16);
    return 16;
}

bool api_from_hotspot(httpd_req_t *req)
{
    static const uint8_t HOTSPOT[4] = {192, 168, 4, 1};
    uint8_t address[16];
    return s_config.setup_mode && api_local_address(req, address) == 4 && memcmp(address, HOTSPOT, 4) == 0;
}

// Sends the refusal itself and returns false if the request may not proceed.
static bool authorised(httpd_req_t *req, auth_level_t level)
{
    if (level == AUTH_PUBLIC || (level == AUTH_SETUP_OR_OWNER && api_from_hotspot(req))) {
        return true;
    }
    char value[256], id[AUTH_ID_LEN + 1];
    if (header(req, "Cookie", value, sizeof(value)) && auth_cookie_value(value, "session", id, sizeof(id))) {
        auth_session_t *session = auth_session_get(id);
        if (session) {
            if (req->method != HTTP_GET) {
                char csrf[AUTH_ID_LEN + 1] = "";
                header(req, "X-CSRF-Token", csrf, sizeof(csrf));
                if (strlen(csrf) != AUTH_ID_LEN || !auth_equal(csrf, session->csrf, AUTH_ID_LEN)) {
                    api_send_error(req, 403, "The page is out of date. Please reload it.");
                    return false;
                }
            }
            return true;
        }
    }
    char token[AUTH_TOKEN_LEN + 1];
    if (header(req, "Authorization", value, sizeof(value)) && auth_token_from_header(value, token, sizeof(token))) {
        if (level == AUTH_ANY && auth_token_matches(AUTH_TOKEN_INTEGRATION, token)) {
            s_integration_seen_us = esp_timer_get_time();
            return true;
        }
        if (level == AUTH_OTBR && auth_token_matches(AUTH_TOKEN_OTBR, token)) {
            return true;
        }
    }
    api_send_error(req, 401, "Please log in.");
    return false;
}

static const route_t *find_route(int method, const char *path, size_t len, bool *path_known)
{
    *path_known = false;
    for (size_t t = 0; t < s_table_count; t++) {
        for (size_t i = 0; i < s_tables[t].count; i++) {
            const route_t *r = &s_tables[t].routes[i];
            size_t n = strlen(r->path);
            bool match = r->path[n - 1] == '*' ? len >= n - 1 && memcmp(path, r->path, n - 1) == 0
                                                : len == n && memcmp(path, r->path, n) == 0;
            if (!match) {
                continue;
            }
            *path_known = true;
            if ((int)r->method == method) {
                return r;
            }
        }
    }
    return NULL;
}

static esp_err_t send_asset(httpd_req_t *req, const web_asset_t *asset)
{
    api_security_headers(req);
    httpd_resp_set_type(req, asset->type);
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)asset->data, asset->length);
}

static esp_err_t dispatch(httpd_req_t *req)
{
    char host[96] = "";
    header(req, "Host", host, sizeof(host));
    if (!auth_host_allowed(host, s_config.hostname, s_extra_host)) {
        // Phones look for a sign-in page on a hotspot by asking for other sites.
        if (s_config.setup_mode) {
            httpd_resp_set_status(req, status_text(302));
            httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
            return httpd_resp_send(req, NULL, 0);
        }
        return api_send_error(req, 421, "Open the router by its address or its .local name.");
    }
    size_t len = strcspn(req->uri, "?");
    bool path_known;
    const route_t *route = find_route(req->method, req->uri, len, &path_known);
    if (route) {
        return authorised(req, route->auth) ? route->handler(req) : ESP_OK;
    }
    if (path_known) {
        return api_send_error(req, 405, "Method not allowed.");
    }
    if (req->method == HTTP_GET) {
        for (size_t i = 0; i < web_asset_count; i++) {
            const web_asset_t *a = &web_assets[i];
            if ((strlen(a->path) == len && memcmp(a->path, req->uri, len) == 0) ||
                (len == 1 && strcmp(a->path, "/index.html") == 0)) {
                return send_asset(req, a);
            }
        }
    }
    return api_send_error(req, 404, "Not found.");
}

void http_server_add_routes(const route_t *routes, size_t count)
{
    if (s_table_count < ROUTE_TABLES) {
        s_tables[s_table_count].routes = routes;
        s_tables[s_table_count].count = count;
        s_table_count++;
    }
}

const http_server_config_t *http_server_config(void)
{
    return &s_config;
}

bool http_server_running(void)
{
    return s_server != NULL;
}

bool http_server_integration_active(void)
{
    return s_integration_seen_us && esp_timer_get_time() - s_integration_seen_us < 5 * 60 * 1000000LL;
}

void http_server_set_extra_host(const char *host)
{
    strlcpy(s_extra_host, host, sizeof(s_extra_host));
}

esp_err_t http_server_start(const http_server_config_t *config)
{
    s_config = *config;
    auth_init();
    httpd_config_t httpd = HTTPD_DEFAULT_CONFIG();
    httpd.stack_size = 8192;
    httpd.uri_match_fn = httpd_uri_match_wildcard;
    httpd.max_uri_handlers = 8;
    httpd.max_resp_headers = 12;
    httpd.max_open_sockets = 7;
    httpd.lru_purge_enable = true;
    esp_err_t err = httpd_start(&s_server, &httpd);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Web server did not start: %s", esp_err_to_name(err));
        s_server = NULL;
        return err;
    }
    static const httpd_method_t METHODS[] = {HTTP_GET, HTTP_POST, HTTP_PUT, HTTP_DELETE};
    for (size_t i = 0; i < sizeof(METHODS) / sizeof(METHODS[0]); i++) {
        const httpd_uri_t uri = {.uri = "/*", .method = METHODS[i], .handler = dispatch};
        httpd_register_uri_handler(s_server, &uri);
    }
    return ESP_OK;
}
