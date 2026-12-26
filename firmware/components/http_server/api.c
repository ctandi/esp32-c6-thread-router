// SPDX-License-Identifier: MPL-2.0
// The local API under /router/v1/: login, status and everything about Thread.
// The description for users is docs/api.yaml.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "api_common.h"
#include "auth.h"
#include "diagnostics.h"
#include "events.h"
#include "hex.h"
#include "mqtt_bridge.h"
#include "radio_tuner.h"
#include "settings.h"
#include "updater.h"

#define ADDRESS_HEX 17

bool api_begin(httpd_req_t *req, jw_t *w, size_t size)
{
    char *buffer = malloc(size);
    if (!buffer) {
        api_send_error(req, 503, "Out of memory.");
        return false;
    }
    jw_init(w, buffer, size);
    jw_object(w, NULL);
    return true;
}

esp_err_t api_send_writer(httpd_req_t *req, jw_t *w)
{
    jw_end_object(w);
    esp_err_t err = w->overflow ? api_send_error(req, 500, "The answer is too large.") : api_send(req, 200, w->buf);
    free(w->buf);
    return err;
}

static void restart_now(void *arg)
{
    esp_restart();
}

void api_restart_soon(void)
{
    static esp_timer_handle_t timer;
    if (!timer) {
        const esp_timer_create_args_t args = {.callback = restart_now, .name = "restart"};
        if (esp_timer_create(&args, &timer) != ESP_OK) {
            esp_restart();
        }
    }
    esp_timer_start_once(timer, 1500000);
}

static uint32_t uptime_s(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000);
}

static esp_err_t get_info(httpd_req_t *req)
{
    const http_server_config_t *config = http_server_config();
    static settings_t s;
    settings_get(&s);
    jw_t w;
    if (!api_begin(req, &w, 512)) {
        return ESP_OK;
    }
    jw_str(&w, "product", "esp-thread-router");
    jw_str(&w, "name", s.name);
    jw_str(&w, "id", config->device_id);
    jw_str(&w, "hostname", config->hostname);
    jw_str(&w, "version", esp_app_get_description()->version);
    jw_bool(&w, "password_set", auth_password_is_set());
    jw_bool(&w, "setup_allowed", !auth_password_is_set() && uptime_s() < AUTH_SETUP_WINDOW_S);
    jw_bool(&w, "wifi_setup", api_from_hotspot(req));
    return api_send_writer(req, &w);
}

// Lets the Home Assistant integration check that a router at a new address is really the one it
// knows, before it sends its token there. The router's own address is part of the answer, so
// passing the question on to the real router does not work.
static esp_err_t post_prove(httpd_req_t *req)
{
    static const char CONTEXT[] = "esp-thread-router identity v1";
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    uint8_t message[sizeof(CONTEXT) - 1 + 16 + 16], proof[32];
    memcpy(message, CONTEXT, sizeof(CONTEXT) - 1);
    const char *nonce = api_string(json, "nonce");
    bool ok = nonce && strlen(nonce) == 32 && hex_decode(nonce, 32, message + sizeof(CONTEXT) - 1, 16) == 16;
    cJSON_Delete(json);
    if (!ok) {
        return api_send_error(req, 400, "Send a nonce of 32 hex characters.");
    }
    size_t address = api_local_address(req, message + sizeof(CONTEXT) - 1 + 16);
    if (address == 0 ||
        !auth_token_prove(AUTH_TOKEN_INTEGRATION, message, sizeof(CONTEXT) - 1 + 16 + address, proof)) {
        return api_send_error(req, 404, "Not found.");
    }
    char text[65], body[80];
    hex_encode(proof, sizeof(proof), text);
    snprintf(body, sizeof(body), "{\"proof\":\"%s\"}", text);
    return api_send(req, 200, body);
}

static esp_err_t start_session(httpd_req_t *req)
{
    char id[AUTH_ID_LEN + 1], csrf[AUTH_ID_LEN + 1], cookie[AUTH_ID_LEN + 64], body[80];
    auth_session_create(id, csrf);
    snprintf(cookie, sizeof(cookie), "session=%s; HttpOnly; SameSite=Strict; Path=/", id);
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    snprintf(body, sizeof(body), "{\"csrf\":\"%s\"}", csrf);
    return api_send(req, 200, body);
}

static esp_err_t post_setup(httpd_req_t *req)
{
    if (auth_password_is_set()) {
        return api_send_error(req, 409, "A password is already set.");
    }
    if (uptime_s() >= AUTH_SETUP_WINDOW_S) {
        return api_send_error(req, 403, "Restart the router, then set the password within 30 minutes.");
    }
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    const char *password = api_string(json, "password");
    esp_err_t err = password ? auth_set_password(password) : ESP_ERR_INVALID_ARG;
    cJSON_Delete(json);
    if (err != ESP_OK) {
        return api_send_error(req, 400, "Use a password of 8 to 64 characters.");
    }
    events_add("Admin password set");
    return start_session(req);
}

static esp_err_t post_login(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    const char *password = api_string(json, "password");
    uint32_t wait = 0;
    bool ok = password && auth_check_password(password, &wait);
    cJSON_Delete(json);
    if (ok) {
        return start_session(req);
    }
    if (wait) {
        char message[80];
        snprintf(message, sizeof(message), "Too many tries. Wait %lu seconds.", (unsigned long)wait);
        return api_send_error(req, 429, message);
    }
    return api_send_error(req, 401, "Wrong password.");
}

static bool session_cookie(httpd_req_t *req, char *id)
{
    char value[256];
    return httpd_req_get_hdr_value_str(req, "Cookie", value, sizeof(value)) == ESP_OK &&
           auth_cookie_value(value, "session", id, AUTH_ID_LEN + 1);
}

// Lets a reloaded page get its CSRF value again.
static esp_err_t get_session(httpd_req_t *req)
{
    char id[AUTH_ID_LEN + 1], body[80];
    auth_session_t *session = session_cookie(req, id) ? auth_session_get(id) : NULL;
    if (!session) {
        return api_send_error(req, 401, "Please log in.");
    }
    snprintf(body, sizeof(body), "{\"csrf\":\"%s\"}", session->csrf);
    return api_send(req, 200, body);
}

static esp_err_t post_logout(httpd_req_t *req)
{
    char id[AUTH_ID_LEN + 1];
    if (session_cookie(req, id)) {
        auth_session_end(id);
    }
    httpd_resp_set_hdr(req, "Set-Cookie", "session=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0");
    return api_send_ok(req);
}

static esp_err_t get_status(httpd_req_t *req)
{
    static diag_snapshot_t s;
    static settings_t settings;
    static update_status_t update;
    static radio_test_t test;
    diag_get(&s);
    settings_get(&settings);
    updater_get_status(&update);
    radio_test_get(&test);
    jw_t w;
    if (!api_begin(req, &w, 2560)) {
        return ESP_OK;
    }
    jw_str(&w, "name", settings.name);
    jw_str(&w, "version", update.current);
    jw_bool(&w, "update_available", update.available);
    jw_str(&w, "latest_version", update.available ? update.latest : update.current);
    jw_bool(&w, "update_running", update.state == UPDATE_DOWNLOADING || update.state == UPDATE_RESTARTING);
    jw_int(&w, "update_progress", update.progress);
    jw_bool(&w, "mqtt_enabled", settings.mqtt_enabled);
    jw_bool(&w, "mqtt_connected", mqtt_bridge_connected());
    jw_bool(&w, "radio_test_running", test.running);
    jw_bool(&w, "has_network", s.thread.has_dataset);
    jw_str(&w, "ip", s.wifi.ip);
    diag_write_values(&w, &s);
    return api_send_writer(req, &w);
}

static void write_rates(jw_t *w, const diag_rates_t *r)
{
    jw_int(w, "attempts", r->attempts);
    jw_hundredths(w, "lost", r->lost);
    jw_hundredths(w, "interrupted", r->interrupted);
    jw_hundredths(w, "busy", r->busy);
    jw_hundredths(w, "retries", r->retries);
}

static esp_err_t get_history(httpd_req_t *req)
{
    static diag_rates_t hours[DIAG_HISTORY_HOURS];
    size_t n = diag_get_history(hours, DIAG_HISTORY_HOURS);
    jw_t w;
    if (!api_begin(req, &w, 3584)) {
        return ESP_OK;
    }
    jw_int(&w, "interval_s", 3600);
    jw_array(&w, "hours");
    for (size_t i = 0; i < n; i++) {
        jw_object(&w, NULL);
        write_rates(&w, &hours[i]);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    return api_send_writer(req, &w);
}

static const char *role_name(tbr_role_t role)
{
    static const char *const NAMES[] = {"disabled", "detached", "child", "router", "leader"};
    return NAMES[role];
}

static esp_err_t get_devices(httpd_req_t *req)
{
    tbr_neighbor_t *neighbors = malloc(sizeof(tbr_neighbor_t) * TBR_NEIGHBORS_MAX);
    tbr_host_t *hosts = malloc(sizeof(tbr_host_t) * TBR_HOSTS_MAX);
    jw_t w;
    if (!neighbors || !hosts || !api_begin(req, &w, 11 * 1024)) {
        free(neighbors);
        free(hosts);
        return neighbors && hosts ? ESP_OK : api_send_error(req, 503, "Out of memory.");
    }
    size_t n = tbr_get_neighbors(neighbors, TBR_NEIGHBORS_MAX);
    jw_array(&w, "neighbors");
    for (size_t i = 0; i < n; i++) {
        const tbr_neighbor_t *d = &neighbors[i];
        jw_object(&w, NULL);
        jw_hex(&w, "address", d->ext_address, 8);
        jw_int(&w, "rloc16", d->rloc16);
        jw_str(&w, "name", d->name);
        jw_str(&w, "role", d->is_child ? "child" : "router");
        jw_bool(&w, "mains_powered", d->mains_powered);
        jw_int(&w, "rssi", d->rssi);
        jw_int(&w, "rssi_last", d->rssi_last);
        jw_int(&w, "link_quality", d->link_quality);
        jw_int(&w, "age_s", d->age_s);
        jw_hundredths(&w, "frame_error", d->frame_error);
        jw_hundredths(&w, "message_error", d->message_error);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    n = tbr_get_hosts(hosts, TBR_HOSTS_MAX);
    jw_array(&w, "hosts");
    for (size_t i = 0; i < n; i++) {
        jw_object(&w, NULL);
        jw_str(&w, "name", hosts[i].name);
        jw_str(&w, "ip", hosts[i].address);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    free(neighbors);
    free(hosts);
    return api_send_writer(req, &w);
}

// Sent in pieces: a large network would not fit into one buffer.
static esp_err_t get_topology(httpd_req_t *req)
{
    tbr_map_t *map = malloc(sizeof(*map));
    char *piece = malloc(2048);
    if (!map || !piece) {
        free(map);
        free(piece);
        return api_send_error(req, 503, "Out of memory.");
    }
    tbr_get_map(map);
    api_security_headers(req);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    snprintf(piece, 2048, "{\"running\":%s,\"complete\":%s,\"routers\":[", map->running ? "true" : "false",
             map->complete ? "true" : "false");
    esp_err_t err = httpd_resp_send_chunk(req, piece, HTTPD_RESP_USE_STRLEN);
    for (int i = 0; i < map->count && err == ESP_OK; i++) {
        const tbr_map_router_t *r = &map->routers[i];
        jw_t w;
        jw_init(&w, piece, 2048);
        w.comma = i > 0;
        jw_object(&w, NULL);
        jw_hex(&w, "address", r->ext_address, 8);
        jw_int(&w, "rloc16", r->rloc16);
        jw_int(&w, "router_id", r->router_id);
        jw_bool(&w, "self", r->is_self);
        jw_bool(&w, "leader", r->is_leader);
        jw_bool(&w, "border_router", r->is_border_router);
        jw_array(&w, "links");
        for (int id = 0; id < TBR_ROUTER_IDS; id++) {
            if (r->link_quality[id]) {
                jw_object(&w, NULL);
                jw_int(&w, "router_id", id);
                jw_int(&w, "quality", r->link_quality[id]);
                jw_end_object(&w);
            }
        }
        jw_end_array(&w);
        jw_array(&w, "children");
        for (int c = 0; c < r->child_count; c++) {
            jw_object(&w, NULL);
            jw_int(&w, "rloc16", r->children[c].rloc16);
            jw_int(&w, "link_quality", r->children[c].link_quality);
            jw_bool(&w, "mains_powered", r->children[c].mains_powered);
            jw_end_object(&w);
        }
        jw_end_array(&w);
        jw_end_object(&w);
        if (!w.overflow) {
            err = httpd_resp_send_chunk(req, piece, HTTPD_RESP_USE_STRLEN);
        }
    }
    free(map);
    free(piece);
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, "]}", 2);
    }
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, NULL, 0);
    }
    return err;
}

static esp_err_t post_topology(httpd_req_t *req)
{
    return tbr_start_map() == ESP_OK ? api_send(req, 202, "{\"ok\":true}")
                                     : api_send_error(req, 409, "Thread is not ready.");
}

static esp_err_t get_thread(httpd_req_t *req)
{
    static tbr_state_t t;
    tbr_get_state(&t);
    uint8_t pending[TBR_TLVS_MAX];
    size_t pending_len = 0;
    jw_t w;
    if (!api_begin(req, &w, 512)) {
        return ESP_OK;
    }
    jw_bool(&w, "available", t.started);
    jw_bool(&w, "has_network", t.has_dataset);
    jw_bool(&w, "enabled", t.role != TBR_ROLE_DISABLED);
    jw_str(&w, "role", role_name(t.role));
    jw_str(&w, "network_name", t.network_name);
    jw_int(&w, "channel", t.channel);
    jw_int(&w, "pan_id", t.pan_id);
    jw_hex(&w, "ext_pan_id", t.ext_pan_id, 8);
    jw_hex(&w, "address", t.ext_address, 8);
    jw_bool(&w, "pending_change", tbr_get_dataset_tlvs(true, pending, &pending_len) == ESP_OK);
    return api_send_writer(req, &w);
}

// Refuses to overwrite a network unless the request says "replace".
static bool may_replace(httpd_req_t *req, const cJSON *json)
{
    static tbr_state_t t;
    tbr_get_state(&t);
    if (!t.started) {
        api_send_error(req, 409, "Thread is not running. Finish the Wi-Fi setup first.");
        return false;
    }
    if (t.has_dataset && !cJSON_IsTrue(cJSON_GetObjectItem(json, "replace"))) {
        api_send_error(req, 409, "There is already a Thread network. Confirm to replace it.");
        return false;
    }
    return true;
}

static esp_err_t post_thread_create(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    if (!may_replace(req, json)) {
        cJSON_Delete(json);
        return ESP_OK;
    }
    const char *name = api_string(json, "name");
    const cJSON *channel_item = cJSON_GetObjectItem(json, "channel");
    int channel = cJSON_IsNumber(channel_item) ? channel_item->valueint : 0;
    char network_name[17] = "";
    bool name_ok = !name || strlen(name) <= 16;
    if (name && name_ok) {
        strlcpy(network_name, name, sizeof(network_name));
    }
    cJSON_Delete(json);
    if (!name_ok || (channel && (channel < 11 || channel > 26))) {
        return api_send_error(req, 400, "Use a name of up to 16 characters and a channel from 11 to 26.");
    }
    tbr_set_enabled(false);
    if (!channel) {
        // No measurement here: it can drop the Wi-Fi connection in the middle of the setup.
        wifi_info_t wifi;
        net_wifi_get_info(&wifi);
        channel = radio_default_channel(wifi.channel);
    }
    if (tbr_create_network((uint8_t)channel, network_name) != ESP_OK) {
        return api_send_error(req, 500, "The network could not be created.");
    }
    return api_send_ok(req);
}

static esp_err_t post_thread_join(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    if (!may_replace(req, json)) {
        cJSON_Delete(json);
        return ESP_OK;
    }
    const char *text = api_string(json, "dataset");
    uint8_t tlvs[TBR_TLVS_MAX];
    int len = text ? hex_decode(text, strlen(text), tlvs, sizeof(tlvs)) : -1;
    cJSON_Delete(json);
    tbr_dataset_t d;
    if (len <= 0 || tbr_parse_dataset(tlvs, len, &d) != ESP_OK || !d.has_network_key || !d.has_channel ||
        !d.has_pan_id || !d.has_ext_pan_id) {
        return api_send_error(req, 400, "That is not a complete Thread dataset.");
    }
    tbr_set_enabled(false);
    esp_err_t err = tbr_set_dataset_tlvs(false, tlvs, len);
    if (err == ESP_OK) {
        err = tbr_set_enabled(true);
    }
    return err == ESP_OK ? api_send_ok(req) : api_send_error(req, 500, "The network could not be joined.");
}

static esp_err_t set_thread(httpd_req_t *req, bool enabled)
{
    return tbr_set_enabled(enabled) == ESP_OK ? api_send_ok(req) : api_send_error(req, 409, "Thread is not ready.");
}

static esp_err_t post_thread_enable(httpd_req_t *req)
{
    events_add("Thread switched on");
    return set_thread(req, true);
}

static esp_err_t post_thread_disable(httpd_req_t *req)
{
    events_add("Thread switched off");
    return set_thread(req, false);
}

static esp_err_t post_thread_leave(httpd_req_t *req)
{
    return tbr_leave() == ESP_OK ? api_send_ok(req) : api_send_error(req, 409, "Thread is not ready.");
}

// Shows the secret of the network. Only for a logged in browser.
static esp_err_t post_thread_dataset(httpd_req_t *req)
{
    uint8_t tlvs[TBR_TLVS_MAX];
    size_t len = 0;
    if (tbr_get_dataset_tlvs(false, tlvs, &len) != ESP_OK) {
        return api_send_error(req, 404, "There is no Thread network.");
    }
    char body[TBR_TLVS_MAX * 2 + 20], hex[TBR_TLVS_MAX * 2 + 1];
    hex_encode(tlvs, len, hex);
    snprintf(body, sizeof(body), "{\"dataset\":\"%s\"}", hex);
    events_add("The Thread network key was shown");
    return api_send(req, 200, body);
}

static esp_err_t post_channel_scan(httpd_req_t *req)
{
    wifi_info_t wifi;
    net_wifi_get_info(&wifi);
    static tbr_state_t t;
    tbr_get_state(&t);
    if (t.role < TBR_ROLE_CHILD) {
        return api_send_error(req, 409, "Thread is not ready.");
    }
    if (radio_scan_start(wifi.channel) != ESP_OK) {
        return api_send_error(req, 409, "A measurement or a radio test is already running.");
    }
    return api_send(req, 202, "{\"ok\":true}");
}

static esp_err_t get_channel_scan(httpd_req_t *req)
{
    static const char *const STATES[] = {"none", "running", "done", "failed"};
    static channel_scan_t scan;  // the server handles one request at a time
    radio_scan_state_t state = radio_scan_get(&scan);
    wifi_info_t wifi;
    net_wifi_get_info(&wifi);
    jw_t w;
    if (!api_begin(req, &w, 2048)) {
        return ESP_OK;
    }
    jw_str(&w, "state", STATES[state]);
    if (state == RADIO_SCAN_DONE) {
        jw_int(&w, "current", scan.current);
        jw_int(&w, "suggested", scan.suggested);
        jw_int(&w, "wifi_channel", wifi.channel);
        jw_array(&w, "channels");
        for (int i = 0; i < 16; i++) {
            jw_object(&w, NULL);
            jw_int(&w, "channel", 11 + i);
            scan.rssi[i] == -128 ? jw_null(&w, "rssi") : jw_int(&w, "rssi", scan.rssi[i]);
            jw_bool(&w, "overlaps_wifi", scan.overlaps_wifi[i]);
            jw_end_object(&w);
        }
        jw_end_array(&w);
    }
    return api_send_writer(req, &w);
}

static esp_err_t post_channel_move(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    const cJSON *item = cJSON_GetObjectItem(json, "channel");
    int channel = cJSON_IsNumber(item) ? item->valueint : 0;
    cJSON_Delete(json);
    // Five minutes, so that sleeping devices hear about it in time.
    esp_err_t err = tbr_change_channel((uint8_t)(channel >= 11 && channel <= 26 ? channel : 0), 300000);
    return err == ESP_OK ? api_send_ok(req) : api_send_error(req, 409, "The channel could not be changed.");
}

static void write_side(jw_t *w, const char *key, const radio_test_side_t *side)
{
    jw_object(w, key);
    jw_int(w, "sent", side->sent);
    jw_int(w, "received", side->received);
    jw_int(w, "avg_ms", side->received ? side->total_ms / side->received : 0);
    jw_end_object(w);
}

static esp_err_t get_radio(httpd_req_t *req)
{
    static const char *const MODES[] = {"balanced", "prefer_thread", "auto"};
    static const char *const VERDICTS[] = {"no_clear_difference", "balanced_better", "prefer_thread_better"};
    static settings_t s;
    static radio_test_t t;
    settings_get(&s);
    radio_test_get(&t);
    jw_t w;
    if (!api_begin(req, &w, 1024)) {
        return ESP_OK;
    }
    jw_str(&w, "mode", MODES[s.radio_mode <= 2 ? s.radio_mode : 0]);
    jw_bool(&w, "prefer_thread", radio_tuner_prefers_thread());
    jw_int(&w, "cca_threshold", s.cca_threshold);
    jw_object(&w, "test");
    jw_bool(&w, "running", t.running);
    jw_bool(&w, "finished", t.finished);
    jw_bool(&w, "aborted", t.aborted);
    jw_int(&w, "rloc16", t.device);
    jw_int(&w, "elapsed_s", t.elapsed_s);
    jw_int(&w, "total_s", t.total_s);
    write_side(&w, "balanced", &t.balanced);
    write_side(&w, "prefer_thread", &t.prefer_thread);
    if (t.finished) {
        jw_str(&w, "verdict", VERDICTS[t.verdict]);
    }
    jw_end_object(&w);
    return api_send_writer(req, &w);
}

// The test pings for 20 minutes, so only start it for a device that is there and listens.
static bool is_powered_neighbor(int rloc16)
{
    tbr_neighbor_t *list = malloc(sizeof(tbr_neighbor_t) * 32);
    if (!list) {
        return false;
    }
    bool found = false;
    for (size_t i = 0, n = tbr_get_neighbors(list, 32); i < n && !found; i++) {
        found = list[i].rloc16 == rloc16 && list[i].mains_powered;
    }
    free(list);
    return found;
}

static esp_err_t post_radio_test(httpd_req_t *req)
{
    cJSON *json = api_read_json(req);
    if (!json) {
        return ESP_OK;
    }
    const cJSON *item = cJSON_GetObjectItem(json, "rloc16");
    int rloc16 = cJSON_IsNumber(item) ? item->valueint : -1;
    cJSON_Delete(json);
    static tbr_state_t t;
    tbr_get_state(&t);
    if (t.role < TBR_ROLE_CHILD || !is_powered_neighbor(rloc16)) {
        return api_send_error(req, 409, "Pick a mains powered device of the running Thread network.");
    }
    return radio_test_start((uint16_t)rloc16) == ESP_OK ? api_send(req, 202, "{\"ok\":true}")
                                                        : api_send_error(req, 409, "A test is already running.");
}

static esp_err_t delete_radio_test(httpd_req_t *req)
{
    radio_test_stop();
    return api_send_ok(req);
}

static esp_err_t get_events(httpd_req_t *req)
{
    event_t *events = malloc(sizeof(event_t) * EVENT_COUNT);
    jw_t w;
    if (!events || !api_begin(req, &w, 5 * 1024)) {
        free(events);
        return events ? ESP_OK : api_send_error(req, 503, "Out of memory.");
    }
    size_t n = events_snapshot(events, EVENT_COUNT);
    jw_int(&w, "uptime_s", uptime_s());
    jw_array(&w, "events");
    for (size_t i = 0; i < n; i++) {
        jw_object(&w, NULL);
        jw_int(&w, "uptime_s", events[i].uptime_s);
        jw_str(&w, "text", events[i].text);
        jw_end_object(&w);
    }
    jw_end_array(&w);
    free(events);
    return api_send_writer(req, &w);
}

static const route_t ROUTES[] = {
    {HTTP_GET, "/router/v1/info", AUTH_PUBLIC, get_info},
    {HTTP_POST, "/router/v1/setup", AUTH_PUBLIC, post_setup},
    {HTTP_POST, "/router/v1/prove", AUTH_PUBLIC, post_prove},
    {HTTP_POST, "/router/v1/login", AUTH_PUBLIC, post_login},
    {HTTP_GET, "/router/v1/session", AUTH_OWNER, get_session},
    {HTTP_POST, "/router/v1/logout", AUTH_OWNER, post_logout},
    {HTTP_GET, "/router/v1/status", AUTH_ANY, get_status},
    {HTTP_GET, "/router/v1/history", AUTH_ANY, get_history},
    {HTTP_GET, "/router/v1/devices", AUTH_ANY, get_devices},
    {HTTP_GET, "/router/v1/topology", AUTH_ANY, get_topology},
    {HTTP_POST, "/router/v1/topology", AUTH_ANY, post_topology},
    {HTTP_GET, "/router/v1/events", AUTH_ANY, get_events},
    {HTTP_GET, "/router/v1/thread", AUTH_ANY, get_thread},
    {HTTP_POST, "/router/v1/thread/create", AUTH_OWNER, post_thread_create},
    {HTTP_POST, "/router/v1/thread/join", AUTH_OWNER, post_thread_join},
    {HTTP_POST, "/router/v1/thread/enable", AUTH_OWNER, post_thread_enable},
    {HTTP_POST, "/router/v1/thread/disable", AUTH_OWNER, post_thread_disable},
    {HTTP_POST, "/router/v1/thread/leave", AUTH_OWNER, post_thread_leave},
    {HTTP_POST, "/router/v1/thread/dataset", AUTH_OWNER, post_thread_dataset},
    {HTTP_POST, "/router/v1/channels/scan", AUTH_OWNER, post_channel_scan},
    {HTTP_GET, "/router/v1/channels/scan", AUTH_OWNER, get_channel_scan},
    {HTTP_POST, "/router/v1/channels/move", AUTH_OWNER, post_channel_move},
    {HTTP_GET, "/router/v1/radio", AUTH_ANY, get_radio},
    {HTTP_POST, "/router/v1/radio/test", AUTH_OWNER, post_radio_test},
    {HTTP_DELETE, "/router/v1/radio/test", AUTH_OWNER, delete_radio_test},
};

void api_register(void)
{
    http_server_add_routes(ROUTES, sizeof(ROUTES) / sizeof(ROUTES[0]));
    api_register_system();
}
