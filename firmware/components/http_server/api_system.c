// SPDX-License-Identifier: MPL-2.0
// The local API: settings, tokens, password, Wi-Fi, updates and diagnostics.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board_logic.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "api_common.h"
#include "auth.h"
#include "diagnostics.h"
#include "events.h"
#include "mqtt_bridge.h"
#include "net_wifi.h"
#include "provisioning.h"
#include "radio_tuner.h"
#include "settings.h"
#include "updater.h"

#define UPLOAD_CHUNK 2048

static const char *const RADIO_MODES[] = {"balanced", "prefer_thread", "auto"};

// ---------- settings ----------

static esp_err_t get_settings(httpd_req_t *req)
{
    static settings_t s;
    settings_get(&s);
    jw_t w;
    if (!api_begin(req, &w, 1536)) {
        return ESP_OK;
    }
    size_t ca_len = 0;
    jw_str(&w, "name", s.name);
    jw_str(&w, "board", board_info(s.board)->id);
    jw_bool(&w, "external_antenna", s.external_antenna);
    jw_str(&w, "radio_mode", RADIO_MODES[s.radio_mode <= 2 ? s.radio_mode : 0]);
    jw_bool(&w, "channel_auto", s.channel_auto);
    jw_int(&w, "cca_threshold", s.cca_threshold);
    jw_bool(&w, "mqtt_enabled", s.mqtt_enabled);
    jw_str(&w, "mqtt_url", s.mqtt_url);
    jw_str(&w, "mqtt_user", s.mqtt_user);
    jw_bool(&w, "mqtt_password_set", s.mqtt_pass[0] != 0);
    jw_bool(&w, "mqtt_ca_set", settings_get_blob("mqtt_ca", NULL, &ca_len) == ESP_OK && ca_len > 0);
    jw_bool(&w, "mqtt_force_discovery", s.mqtt_force_discovery);
    jw_bool(&w, "update_check", s.update_check);
    jw_bool(&w, "update_auto", s.update_auto);
    jw_bool(&w, "update_beta", s.update_beta);
    jw_str(&w, "update_url", s.update_url);
    jw_str(&w, "extra_host", s.extra_host);
    jw_str(&w, "wifi_ssid", s.wifi_ssid);
    return api_send_writer(req, &w);
}

// Applies one optional member. Returns false if it is there but not acceptable.
static bool take_text(const cJSON *json, const char *name, char *out, size_t size)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, name);
    if (!item) {
        return true;
    }
    if (!cJSON_IsString(item) || strlen(item->valuestring) >= size) {
        return false;
    }
    strlcpy(out, item->valuestring, size);
    return true;
}

static bool take_bool(const cJSON *json, const char *name, bool *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, name);
    if (!item) {
        return true;
    }
    if (!cJSON_IsBool(item)) {
        return false;
    }
    *out = cJSON_IsTrue(item);
    return true;
}

static bool take_choice(const cJSON *json, const char *name, const char *const *choices, int count, uint8_t *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, name);
    if (!item) {
        return true;
    }
    for (int i = 0; cJSON_IsString(item) && i < count; i++) {
        if (strcmp(item->valuestring, choices[i]) == 0) {
            *out = (uint8_t)i;
            return true;
        }
    }
    return false;
}

static bool take_board(const cJSON *json, uint8_t *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, "board");
    if (!item) {
        return true;
    }
    int number = cJSON_IsString(item) ? board_number(item->valuestring) : -1;
    if (number < 0) {
        return false;
    }
    *out = (uint8_t)number;
    return true;
}

static bool url_ok(const char *url, const char *a, const char *b)
{
    // A login inside the address would end up in the settings page and logs.
    return url[0] == 0 || ((strncmp(url, a, strlen(a)) == 0 || strncmp(url, b, strlen(b)) == 0) && !strchr(url, '@'));
}

static esp_err_t post_settings(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    static settings_t s, before;
    settings_get(&s);
    before = s;
    const char *bad = NULL;
    if (!take_text(json, "name", s.name, sizeof(s.name)) || !s.name[0]) bad = "name";
    if (!take_board(json, &s.board)) bad = "board";
    if (!take_bool(json, "external_antenna", &s.external_antenna)) bad = "external_antenna";
    if (!take_choice(json, "radio_mode", RADIO_MODES, 3, &s.radio_mode)) bad = "radio_mode";
    if (!take_bool(json, "channel_auto", &s.channel_auto)) bad = "channel_auto";
    const cJSON *cca = cJSON_GetObjectItemCaseSensitive(json, "cca_threshold");
    if (cca) {
        if (!cJSON_IsNumber(cca) || cca->valueint < -95 || cca->valueint > -55) {
            bad = "cca_threshold";
        } else {
            s.cca_threshold = (int8_t)cca->valueint;
        }
    }
    if (!take_bool(json, "mqtt_enabled", &s.mqtt_enabled)) bad = "mqtt_enabled";
    if (!take_text(json, "mqtt_url", s.mqtt_url, sizeof(s.mqtt_url)) || !url_ok(s.mqtt_url, "mqtt://", "mqtts://")) {
        bad = "mqtt_url";
    }
    if (!take_text(json, "mqtt_user", s.mqtt_user, sizeof(s.mqtt_user))) bad = "mqtt_user";
    if (!take_text(json, "mqtt_password", s.mqtt_pass, sizeof(s.mqtt_pass))) bad = "mqtt_password";
    if (!take_bool(json, "mqtt_force_discovery", &s.mqtt_force_discovery)) bad = "mqtt_force_discovery";
    if (!take_bool(json, "update_check", &s.update_check)) bad = "update_check";
    if (!take_bool(json, "update_auto", &s.update_auto)) bad = "update_auto";
    if (!take_bool(json, "update_beta", &s.update_beta)) bad = "update_beta";
    if (!take_text(json, "update_url", s.update_url, sizeof(s.update_url)) ||
        !url_ok(s.update_url, "https://", "http://")) {
        bad = "update_url";
    }
    if (!take_text(json, "extra_host", s.extra_host, sizeof(s.extra_host))) bad = "extra_host";
    const char *ca = api_string(json, "mqtt_ca");
    if (ca && ca[0] && (strlen(ca) >= SETTINGS_CA_MAX || !strstr(ca, "-----BEGIN CERTIFICATE-----"))) {
        bad = "mqtt_ca";
    }
    if (bad) {
        cJSON_Delete(json);
        char message[64];
        snprintf(message, sizeof(message), "This setting is not valid: %s", bad);
        return api_send_error(req, 400, message);
    }
    if (ca) {
        if (ca[0]) {
            settings_set_blob("mqtt_ca", ca, strlen(ca));
        } else {
            settings_erase_key("mqtt_ca");
        }
    }
    cJSON_Delete(json);
    if (settings_save(&s) != ESP_OK) {
        return api_send_error(req, 500, "The settings could not be saved.");
    }
    events_add("Settings changed");
    radio_tuner_apply();
    http_server_set_extra_host(s.extra_host);
    bool mqtt_changed = ca || s.mqtt_enabled != before.mqtt_enabled || strcmp(s.mqtt_url, before.mqtt_url) ||
                        strcmp(s.mqtt_user, before.mqtt_user) || strcmp(s.mqtt_pass, before.mqtt_pass) ||
                        s.mqtt_force_discovery != before.mqtt_force_discovery || strcmp(s.name, before.name);
    if (mqtt_changed) {
        mqtt_bridge_apply();
    }
    bool restart = s.board != before.board || s.external_antenna != before.external_antenna ||
                   strcmp(s.name, before.name);
    char body[40];
    snprintf(body, sizeof(body), "{\"restart_needed\":%s}", restart ? "true" : "false");
    return api_send(req, 200, body);
}

// ---------- tokens, password, restart ----------

static esp_err_t get_tokens(httpd_req_t *req)
{
    jw_t w;
    if (!api_begin(req, &w, 128)) {
        return ESP_OK;
    }
    jw_bool(&w, AUTH_TOKEN_INTEGRATION, auth_token_exists(AUTH_TOKEN_INTEGRATION));
    jw_bool(&w, AUTH_TOKEN_OTBR, auth_token_exists(AUTH_TOKEN_OTBR));
    return api_send_writer(req, &w);
}

static esp_err_t post_tokens(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    char name[16] = "";
    const char *given = api_string(json, "name");
    if (given) {
        strlcpy(name, given, sizeof(name));
    }
    cJSON_Delete(json);
    char token[AUTH_TOKEN_LEN + 1];
    if (!auth_token_name_valid(name) || auth_token_create(name, token) != ESP_OK) {
        return api_send_error(req, 400, "Unknown kind of token.");
    }
    events_add("New access token: %s", name);
    jw_t w;
    if (!api_begin(req, &w, 384)) {
        return ESP_OK;
    }
    jw_str(&w, "token", token);
    if (strcmp(name, AUTH_TOKEN_OTBR) == 0) {
        wifi_info_t wifi;
        net_wifi_get_info(&wifi);
        char url[AUTH_TOKEN_LEN + 40];
        snprintf(url, sizeof(url), "http://ha:%s@%s", token, wifi.ip);
        jw_str(&w, "url", url);
    } else {
        mqtt_bridge_apply();  // the integration replaces MQTT discovery
    }
    return api_send_writer(req, &w);
}

static esp_err_t delete_token(httpd_req_t *req)
{
    const char *name = strrchr(req->uri, '/') + 1;
    if (auth_token_revoke(name) != ESP_OK) {
        return api_send_error(req, 404, "Unknown kind of token.");
    }
    events_add("Access token removed: %s", name);
    mqtt_bridge_apply();
    return api_send_ok(req);
}

static esp_err_t post_password(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    const char *old = api_string(json, "old"), *fresh = api_string(json, "new");
    uint32_t wait = 0;
    int status = 200;
    if (!old || !auth_check_password(old, &wait)) {
        status = wait ? 429 : 403;
    } else if (!fresh || auth_set_password(fresh) != ESP_OK) {
        status = 400;
    }
    cJSON_Delete(json);
    if (status != 200) {
        return api_send_error(req, status, status == 400 ? "Use a password of 8 to 64 characters."
                                           : status == 429 ? "Too many tries. Wait a while."
                                                           : "The old password is wrong.");
    }
    auth_session_end_all();
    events_add("Admin password changed");
    char id[AUTH_ID_LEN + 1], csrf[AUTH_ID_LEN + 1], cookie[AUTH_ID_LEN + 64], body[80];
    auth_session_create(id, csrf);
    snprintf(cookie, sizeof(cookie), "session=%s; HttpOnly; SameSite=Strict; Path=/", id);
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    snprintf(body, sizeof(body), "{\"csrf\":\"%s\"}", csrf);
    return api_send(req, 200, body);
}

// A restart during the self-test would undo the new firmware.
static bool still_testing(httpd_req_t *req)
{
    static update_status_t u;
    updater_get_status(&u);
    if (u.testing) {
        api_send_error(req, 409, "The new firmware is still testing itself. Try again in a few minutes.");
    }
    return u.testing;
}

static esp_err_t post_restart(httpd_req_t *req)
{
    if (still_testing(req)) {
        return ESP_OK;
    }
    events_add("Restart requested");
    api_restart_soon();
    return api_send_ok(req);
}

static esp_err_t post_factory_reset(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    const char *password = api_string(json, "password");
    uint32_t wait = 0;
    bool ok = password && auth_check_password(password, &wait);
    cJSON_Delete(json);
    if (!ok) {
        return api_send_error(req, wait ? 429 : 403, "Wrong password.");
    }
    api_send_ok(req);
    vTaskDelay(pdMS_TO_TICKS(500));
    settings_factory_reset();
    esp_restart();
    return ESP_OK;
}

// ---------- Wi-Fi ----------

typedef enum { WIFI_IDLE, WIFI_CONNECTING, WIFI_CONNECTED, WIFI_FAILED } wifi_change_t;
static volatile wifi_change_t s_change;
static char s_new_ssid[33], s_new_pass[65];

static esp_err_t get_wifi_scan(httpd_req_t *req)
{
    wifi_ap_t *list = malloc(sizeof(wifi_ap_t) * NET_WIFI_SCAN_MAX);
    jw_t w;
    if (!list || !api_begin(req, &w, 3072)) {
        free(list);
        return list ? ESP_OK : api_send_error(req, 503, "Out of memory.");
    }
    int n = net_wifi_scan(list, NET_WIFI_SCAN_MAX);
    jw_array(&w, "networks");
    for (int i = 0; i < n; i++) {
        jw_object(&w, NULL);
        jw_str(&w, "ssid", list[i].ssid);
        jw_int(&w, "rssi", list[i].rssi);
        jw_bool(&w, "secure", list[i].secure);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    free(list);
    return api_send_writer(req, &w);
}

static void wifi_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1000));  // let the answer reach the browser
    bool ok = provisioning_apply_wifi(s_new_ssid, s_new_pass);
    memset(s_new_pass, 0, sizeof(s_new_pass));
    s_change = ok ? WIFI_CONNECTED : WIFI_FAILED;
    events_add(ok ? "Wi-Fi settings changed" : "The new Wi-Fi settings did not work");
    if (ok && http_server_config()->setup_mode) {
        vTaskDelay(pdMS_TO_TICKS(15000));  // time to read the new address
        esp_restart();
    }
    vTaskDelete(NULL);
}

static esp_err_t post_wifi(httpd_req_t *req)
{
    if (s_change == WIFI_CONNECTING) {
        return api_send_error(req, 409, "Already connecting.");
    }
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    const char *ssid = api_string(json, "ssid"), *password = api_string(json, "password");
    bool ok = ssid && password && ssid[0] && strlen(ssid) < sizeof(s_new_ssid) && strlen(password) < sizeof(s_new_pass);
    if (ok) {
        strlcpy(s_new_ssid, ssid, sizeof(s_new_ssid));
        strlcpy(s_new_pass, password, sizeof(s_new_pass));
    }
    cJSON_Delete(json);
    if (!ok) {
        return api_send_error(req, 400, "Enter the Wi-Fi name and password.");
    }
    s_change = WIFI_CONNECTING;
    if (xTaskCreate(wifi_task, "wifi_change", 4096, NULL, 3, NULL) != pdPASS) {
        s_change = WIFI_FAILED;
        return api_send_error(req, 503, "Out of memory.");
    }
    return api_send(req, 202, "{\"ok\":true}");
}

static esp_err_t get_wifi(httpd_req_t *req)
{
    static const char *const STATES[] = {"idle", "connecting", "connected", "failed"};
    wifi_info_t info;
    net_wifi_get_info(&info);
    jw_t w;
    if (!api_begin(req, &w, 192)) {
        return ESP_OK;
    }
    jw_str(&w, "state", STATES[s_change]);
    jw_str(&w, "ip", info.ip);
    jw_str(&w, "hostname", http_server_config()->hostname);
    return api_send_writer(req, &w);
}

// ---------- updates ----------

static esp_err_t get_update(httpd_req_t *req)
{
    static const char *const STATES[] = {"idle", "checking", "downloading", "restarting", "failed"};
    static update_status_t u;
    updater_get_status(&u);
    jw_t w;
    if (!api_begin(req, &w, 1024)) {
        return ESP_OK;
    }
    jw_str(&w, "state", STATES[u.state]);
    jw_int(&w, "progress", u.progress);
    jw_str(&w, "current", u.current);
    jw_bool(&w, "checked", u.checked);
    jw_bool(&w, "available", u.available);
    jw_bool(&w, "testing", u.testing);
    jw_str(&w, "latest", u.latest);
    jw_str(&w, "notes", u.notes);
    jw_str(&w, "error", u.error);
    return api_send_writer(req, &w);
}

static esp_err_t post_update_check(httpd_req_t *req)
{
    return updater_check() == ESP_OK ? api_send(req, 202, "{\"ok\":true}")
                                     : api_send_error(req, 409, "The updater is busy.");
}

static esp_err_t post_update_install(httpd_req_t *req)
{
    return updater_install() == ESP_OK ? api_send(req, 202, "{\"ok\":true}")
                                       : api_send_error(req, 409, "The updater is busy.");
}

static esp_err_t post_update_upload(httpd_req_t *req)
{
    char type[40] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type));
    if (strcmp(type, "application/octet-stream") != 0) {
        return api_send_error(req, 415, "Send the firmware file as application/octet-stream.");
    }
    char *chunk = malloc(UPLOAD_CHUNK);
    if (!chunk) {
        return api_send_error(req, 503, "Out of memory.");
    }
    if (updater_upload_begin(req->content_len) != ESP_OK) {
        free(chunk);
        return api_send_error(req, 409, "The file does not fit or the updater is busy.");
    }
    size_t left = req->content_len;
    esp_err_t err = ESP_OK;
    while (left > 0 && err == ESP_OK) {
        int n = httpd_req_recv(req, chunk, left < UPLOAD_CHUNK ? left : UPLOAD_CHUNK);
        if (n <= 0) {
            updater_upload_abort();
            free(chunk);
            return ESP_FAIL;
        }
        left -= n;
        err = updater_upload_write(chunk, n);
    }
    free(chunk);
    if (err != ESP_OK) {
        updater_upload_abort();
        return api_send_error(req, 400, "This is not a firmware file.");
    }
    if (updater_upload_finish() != ESP_OK) {
        return api_send_error(req, 400, "The file is damaged, unsigned or for another device. Nothing was changed.");
    }
    api_restart_soon();
    return api_send_ok(req);
}

// ---------- diagnostic file ----------

// Only the last two bytes of a radio address: enough to tell devices apart.
static void write_short_address(jw_t *w, const uint8_t *ext)
{
    jw_hex(w, "address_end", ext + 6, 2);
}

// Must never contain Wi-Fi details, keys, tokens or the dataset.
static esp_err_t get_diagnostics(httpd_req_t *req)
{
    static diag_snapshot_t s;
    static settings_t settings;
    static diag_rates_t hours[DIAG_HISTORY_HOURS];
    tbr_neighbor_t *neighbors = malloc(sizeof(tbr_neighbor_t) * TBR_NEIGHBORS_MAX);
    event_t *events = malloc(sizeof(event_t) * EVENT_COUNT);
    jw_t w;
    if (!neighbors || !events || !api_begin(req, &w, 16 * 1024)) {
        free(neighbors);
        free(events);
        return neighbors && events ? ESP_OK : api_send_error(req, 503, "Out of memory.");
    }
    diag_get(&s);
    settings_get(&settings);
    jw_str(&w, "product", "esp-thread-router");
    jw_str(&w, "version", esp_app_get_description()->version);
    jw_str(&w, "board", board_info(settings.board)->id);
    jw_bool(&w, "external_antenna", settings.external_antenna);
    jw_str(&w, "radio_mode", RADIO_MODES[settings.radio_mode <= 2 ? settings.radio_mode : 0]);
    jw_int(&w, "cca_threshold", settings.cca_threshold);
    jw_bool(&w, "mqtt_enabled", settings.mqtt_enabled);
    diag_write_values(&w, &s);
    jw_object(&w, "radio_counters");
    jw_int(&w, "attempts", s.counters.tx_total + s.counters.tx_retry);
    jw_int(&w, "cut_off_by_wifi", s.interrupted);
    jw_int(&w, "wifi_breaks_all", radio_tuner_breaks());
    jw_int(&w, "channel_not_available", s.counters.tx_err_cca);
    jw_int(&w, "received", s.counters.rx_total);
    jw_end_object(&w);
    size_t n = diag_get_history(hours, DIAG_HISTORY_HOURS);
    jw_array(&w, "hours");
    for (size_t i = 0; i < n; i++) {
        jw_object(&w, NULL);
        jw_int(&w, "attempts", hours[i].attempts);
        jw_hundredths(&w, "lost", hours[i].lost);
        jw_hundredths(&w, "interrupted", hours[i].interrupted);
        jw_hundredths(&w, "busy", hours[i].busy);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    n = tbr_get_neighbors(neighbors, TBR_NEIGHBORS_MAX);
    jw_array(&w, "neighbors");
    for (size_t i = 0; i < n; i++) {
        jw_object(&w, NULL);
        write_short_address(&w, neighbors[i].ext_address);
        jw_bool(&w, "child", neighbors[i].is_child);
        jw_bool(&w, "mains_powered", neighbors[i].mains_powered);
        jw_int(&w, "rssi", neighbors[i].rssi);
        jw_int(&w, "link_quality", neighbors[i].link_quality);
        jw_hundredths(&w, "frame_error", neighbors[i].frame_error);
        jw_int(&w, "age_s", neighbors[i].age_s);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    n = events_snapshot(events, EVENT_COUNT);
    jw_array(&w, "events");
    for (size_t i = 0; i < n; i++) {
        jw_object(&w, NULL);
        jw_int(&w, "uptime_s", events[i].uptime_s);
        jw_str(&w, "text", events[i].text);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    free(neighbors);
    free(events);
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"thread-router-diagnostics.json\"");
    return api_send_writer(req, &w);
}

static const route_t ROUTES[] = {
    {HTTP_GET, "/router/v1/settings", AUTH_OWNER, get_settings},
    {HTTP_POST, "/router/v1/settings", AUTH_OWNER, post_settings},
    {HTTP_GET, "/router/v1/tokens", AUTH_OWNER, get_tokens},
    {HTTP_POST, "/router/v1/tokens", AUTH_OWNER, post_tokens},
    {HTTP_DELETE, "/router/v1/tokens/*", AUTH_OWNER, delete_token},
    {HTTP_POST, "/router/v1/password", AUTH_OWNER, post_password},
    {HTTP_POST, "/router/v1/restart", AUTH_OWNER, post_restart},
    {HTTP_POST, "/router/v1/factory_reset", AUTH_OWNER, post_factory_reset},
    {HTTP_GET, "/router/v1/wifi", AUTH_SETUP_OR_OWNER, get_wifi},
    {HTTP_GET, "/router/v1/wifi/scan", AUTH_SETUP_OR_OWNER, get_wifi_scan},
    {HTTP_POST, "/router/v1/wifi", AUTH_SETUP_OR_OWNER, post_wifi},
    {HTTP_GET, "/router/v1/update", AUTH_ANY, get_update},
    {HTTP_POST, "/router/v1/update/check", AUTH_ANY, post_update_check},
    {HTTP_POST, "/router/v1/update/install", AUTH_ANY, post_update_install},
    {HTTP_POST, "/router/v1/update/upload", AUTH_OWNER, post_update_upload},
    {HTTP_GET, "/router/v1/diagnostics", AUTH_ANY, get_diagnostics},
};

void api_register_system(void)
{
    http_server_add_routes(ROUTES, sizeof(ROUTES) / sizeof(ROUTES[0]));
}
