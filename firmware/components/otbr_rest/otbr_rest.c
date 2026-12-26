// SPDX-License-Identifier: MPL-2.0
// Follows the REST interface of OpenThread's border router (ot-br-posix) as far
// as the python-otbr-api library uses it, with its camelCase field names.
#include "otbr_rest.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lwip/sockets.h"
#include "events.h"
#include "hex.h"
#include "http_server.h"
#include "json_writer.h"
#include "thread_br.h"

#define BODY_MAX 2048

static esp_err_t send_text_json(httpd_req_t *req, const char *text)
{
    char body[128];
    jw_t w;
    jw_init(&w, body, sizeof(body));
    jw_str(&w, NULL, text);
    return api_send(req, 200, body);
}

static esp_err_t send_hex_json(httpd_req_t *req, const uint8_t *data, size_t length)
{
    char text[65];
    hex_encode(data, length > 32 ? 32 : length, text);
    return send_text_json(req, text);
}

// Home Assistant asks this first to learn which field names to use.
static esp_err_t get_actions(httpd_req_t *req)
{
    return api_send(req, 200, "{\"data\":[]}");
}

static esp_err_t get_ba_id(httpd_req_t *req)
{
    uint8_t id[16];
    if (tbr_border_agent_id(id) != ESP_OK) {
        return api_send_error(req, 503, "Thread is not running.");
    }
    return send_hex_json(req, id, sizeof(id));
}

static esp_err_t get_ext_address(httpd_req_t *req)
{
    static tbr_state_t t;
    tbr_get_state(&t);
    return send_hex_json(req, t.ext_address, 8);
}

static esp_err_t get_version(httpd_req_t *req)
{
    return send_text_json(req, tbr_version());
}

static esp_err_t get_state(httpd_req_t *req)
{
    static const char *const NAMES[] = {"disabled", "detached", "child", "router", "leader"};
    static tbr_state_t t;
    tbr_get_state(&t);
    return send_text_json(req, NAMES[t.role]);
}

static esp_err_t put_state(httpd_req_t *req)
{
    char *body = api_read_body(req, 32, NULL);
    if (!body) {
        return ESP_OK;
    }
    bool enable = strstr(body, "enable") != NULL, disable = strstr(body, "disable") != NULL;
    free(body);
    if (!enable && !disable) {
        return api_send_error(req, 400, "Send enable or disable.");
    }
    events_add(enable ? "Thread switched on by the smart home" : "Thread switched off by the smart home");
    return tbr_set_enabled(enable && !disable) == ESP_OK ? api_send(req, 200, NULL)
                                                         : api_send_error(req, 409, "Thread is not ready.");
}

static esp_err_t delete_node(httpd_req_t *req)
{
    events_add("Thread network removed by the smart home");
    return tbr_leave() == ESP_OK ? api_send(req, 200, NULL) : api_send_error(req, 409, "Thread is not ready.");
}

// ---------- datasets ----------

static void write_timestamp(jw_t *w, const char *key, uint64_t seconds, uint16_t ticks, bool authoritative)
{
    jw_object(w, key);
    jw_int(w, "seconds", (long long)seconds);
    jw_int(w, "ticks", ticks);
    jw_bool(w, "authoritative", authoritative);
    jw_end_object(w);
}

static void write_fields(jw_t *w, const tbr_dataset_t *d)
{
    if (d->has_active_timestamp) {
        write_timestamp(w, "activeTimestamp", d->active_seconds, d->active_ticks, d->active_authoritative);
    }
    if (d->has_channel_mask) {
        jw_int(w, "channelMask", d->channel_mask);
    }
    if (d->has_channel) {
        jw_int(w, "channel", d->channel);
    }
    if (d->has_ext_pan_id) {
        jw_hex(w, "extPanId", d->ext_pan_id, 8);
    }
    if (d->has_mesh_local_prefix) {
        uint8_t address[16] = {0};
        memcpy(address, d->mesh_local_prefix, 8);
        char text[INET6_ADDRSTRLEN + 4];
        inet_ntop(AF_INET6, address, text, INET6_ADDRSTRLEN);
        strlcat(text, "/64", sizeof(text));
        jw_str(w, "meshLocalPrefix", text);
    }
    if (d->has_network_key) {
        jw_hex(w, "networkKey", d->network_key, 16);
    }
    if (d->has_network_name) {
        jw_str(w, "networkName", d->network_name);
    }
    if (d->has_pan_id) {
        jw_int(w, "panId", d->pan_id);
    }
    if (d->has_pskc) {
        jw_hex(w, "pskc", d->pskc, 16);
    }
    if (d->has_security_policy) {
        jw_object(w, "securityPolicy");
        jw_int(w, "rotationTime", d->rotation_time);
        jw_bool(w, "obtainNetworkKey", d->obtain_network_key);
        jw_bool(w, "nativeCommissioning", d->native_commissioning);
        jw_bool(w, "routers", d->routers);
        jw_bool(w, "externalCommissioning", d->external_commissioning);
        jw_bool(w, "commercialCommissioning", d->commercial_commissioning);
        jw_bool(w, "autonomousEnrollment", d->autonomous_enrollment);
        jw_bool(w, "networkKeyProvisioning", d->network_key_provisioning);
        jw_bool(w, "tobleLink", d->toble_link);
        jw_bool(w, "nonCcmRouters", d->non_ccm_routers);
        jw_end_object(w);
    }
}

static esp_err_t get_dataset(httpd_req_t *req, bool pending)
{
    uint8_t tlvs[TBR_TLVS_MAX];
    size_t len = 0;
    if (tbr_get_dataset_tlvs(pending, tlvs, &len) != ESP_OK) {
        return api_send(req, 204, NULL);
    }
    char accept[40] = "";
    httpd_req_get_hdr_value_str(req, "Accept", accept, sizeof(accept));
    if (strncmp(accept, "text/plain", 10) == 0) {
        char hex[TBR_TLVS_MAX * 2 + 1];
        hex_encode(tlvs, len, hex);
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, hex, HTTPD_RESP_USE_STRLEN);
    }
    tbr_dataset_t d;
    if (tbr_parse_dataset(tlvs, len, &d) != ESP_OK) {
        return api_send_error(req, 500, "The stored network is damaged.");
    }
    char *buffer = malloc(1280);
    if (!buffer) {
        return api_send_error(req, 503, "Out of memory.");
    }
    jw_t w;
    jw_init(&w, buffer, 1280);
    jw_object(&w, NULL);
    if (pending) {
        jw_object(&w, "activeDataset");
        write_fields(&w, &d);
        jw_end_object(&w);
        if (d.has_delay) {
            jw_int(&w, "delay", d.delay_ms);
        }
        if (d.has_pending_timestamp) {
            write_timestamp(&w, "pendingTimestamp", d.pending_seconds, d.pending_ticks, d.pending_authoritative);
        }
    } else {
        write_fields(&w, &d);
    }
    jw_end_object(&w);
    esp_err_t err = api_send(req, 200, w.buf);
    free(buffer);
    return err;
}

static bool read_hex_field(const cJSON *json, const char *name, uint8_t *out, size_t size, bool *present)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, name);
    if (!item) {
        return true;
    }
    *present = true;
    return cJSON_IsString(item) && hex_decode(item->valuestring, strlen(item->valuestring), out, size) == (int)size;
}

static bool read_number(const cJSON *json, const char *name, uint32_t *out, bool *present)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(json, name);
    if (!item) {
        return true;
    }
    if (!cJSON_IsNumber(item) || item->valuedouble < 0) {
        return false;
    }
    *out = (uint32_t)item->valuedouble;
    *present = true;
    return true;
}

static void read_timestamp(const cJSON *json, const char *name, uint64_t *seconds, uint16_t *ticks,
                           bool *authoritative, bool *present)
{
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(json, name);
    if (!cJSON_IsObject(t)) {
        return;
    }
    const cJSON *s = cJSON_GetObjectItem(t, "seconds"), *k = cJSON_GetObjectItem(t, "ticks");
    *seconds = cJSON_IsNumber(s) ? (uint64_t)s->valuedouble : 1;
    *ticks = cJSON_IsNumber(k) ? (uint16_t)k->valueint : 0;
    *authoritative = cJSON_IsTrue(cJSON_GetObjectItem(t, "authoritative"));
    *present = true;
}

static bool read_fields(const cJSON *json, tbr_dataset_t *d)
{
    uint32_t number = 0;
    bool present = false;
    read_timestamp(json, "activeTimestamp", &d->active_seconds, &d->active_ticks, &d->active_authoritative,
                   &d->has_active_timestamp);
    if (!read_number(json, "channel", &number, &d->has_channel)) return false;
    d->channel = (uint16_t)number;
    if (d->has_channel && (d->channel < 11 || d->channel > 26)) return false;
    if (!read_number(json, "channelMask", &d->channel_mask, &d->has_channel_mask)) return false;
    number = 0;
    if (!read_number(json, "panId", &number, &d->has_pan_id)) return false;
    d->pan_id = (uint16_t)number;
    if (!read_hex_field(json, "extPanId", d->ext_pan_id, 8, &d->has_ext_pan_id)) return false;
    if (!read_hex_field(json, "networkKey", d->network_key, 16, &d->has_network_key)) return false;
    if (!read_hex_field(json, "pskc", d->pskc, 16, &d->has_pskc)) return false;
    const char *name = api_string(json, "networkName");
    if (name) {
        if (!name[0] || strlen(name) > 16) return false;
        strlcpy(d->network_name, name, sizeof(d->network_name));
        d->has_network_name = true;
    }
    const char *prefix = api_string(json, "meshLocalPrefix");
    if (prefix) {
        char text[INET6_ADDRSTRLEN];
        strlcpy(text, prefix, sizeof(text));
        char *slash = strchr(text, '/');
        if (slash) *slash = 0;
        uint8_t address[16];
        if (inet_pton(AF_INET6, text, address) != 1) return false;
        memcpy(d->mesh_local_prefix, address, 8);
        d->has_mesh_local_prefix = true;
    }
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(json, "securityPolicy");
    if (cJSON_IsObject(p)) {
#define FLAG(field, key, fallback) \
    d->field = cJSON_GetObjectItem(p, key) ? cJSON_IsTrue(cJSON_GetObjectItem(p, key)) : (fallback)
        number = 672;
        if (!read_number(p, "rotationTime", &number, &present)) return false;
        d->rotation_time = (uint16_t)number;
        FLAG(obtain_network_key, "obtainNetworkKey", true);
        FLAG(native_commissioning, "nativeCommissioning", true);
        FLAG(routers, "routers", true);
        FLAG(external_commissioning, "externalCommissioning", true);
        FLAG(commercial_commissioning, "commercialCommissioning", false);
        FLAG(autonomous_enrollment, "autonomousEnrollment", false);
        FLAG(network_key_provisioning, "networkKeyProvisioning", false);
        FLAG(toble_link, "tobleLink", true);
        FLAG(non_ccm_routers, "nonCcmRouters", false);
#undef FLAG
        d->has_security_policy = true;
    }
    return true;
}

// Reads the body as TLVs, either sent as hex text or built from JSON.
static bool body_to_tlvs(httpd_req_t *req, bool pending, uint8_t *tlvs, size_t *len)
{
    char type[40] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type));
    size_t body_len = 0;
    char *body = api_read_body(req, BODY_MAX, &body_len);
    if (!body) {
        return false;
    }
    bool ok = false;
    if (strncmp(type, "text/plain", 10) == 0) {
        int n = hex_decode(body, body_len, tlvs, TBR_TLVS_MAX);
        ok = n > 0;
        *len = ok ? (size_t)n : 0;
    } else if (strncmp(type, "application/json", 16) == 0) {
        cJSON *json = cJSON_Parse(body);
        tbr_dataset_t change = {0};
        const cJSON *fields = pending ? cJSON_GetObjectItem(json, "activeDataset") : json;
        ok = cJSON_IsObject(json) && (!fields || read_fields(fields, &change));
        if (ok && pending) {
            uint32_t delay = 300000;
            bool present = false;
            ok = read_number(json, "delay", &delay, &present);
            change.has_delay = true;
            change.delay_ms = delay;
            read_timestamp(json, "pendingTimestamp", &change.pending_seconds, &change.pending_ticks,
                           &change.pending_authoritative, &change.has_pending_timestamp);
        }
        if (ok) {
            uint8_t base[TBR_TLVS_MAX];
            size_t base_len = 0;
            bool have_base = tbr_get_dataset_tlvs(false, base, &base_len) == ESP_OK;
            if (pending && have_base) {
                // A change must carry newer time stamps than what devices have now.
                tbr_dataset_t current;
                tbr_parse_dataset(base, base_len, &current);
                if (!change.has_active_timestamp) {
                    change.has_active_timestamp = true;
                    change.active_seconds = current.active_seconds + 1;
                }
                if (!change.has_pending_timestamp) {
                    change.has_pending_timestamp = true;
                    change.pending_seconds = change.active_seconds;
                }
            }
            ok = (!pending || have_base) &&
                 tbr_build_dataset(&change, have_base ? base : NULL, base_len, tlvs, len) == ESP_OK;
        }
        cJSON_Delete(json);
    }
    free(body);
    if (!ok) {
        api_send_error(req, 400, "That is not a valid dataset.");
    }
    return ok;
}

static esp_err_t put_dataset(httpd_req_t *req, bool pending)
{
    uint8_t old[TBR_TLVS_MAX];
    size_t old_len = 0;
    bool existed = tbr_get_dataset_tlvs(pending, old, &old_len) == ESP_OK;
    char match[8] = "";
    httpd_req_get_hdr_value_str(req, "If-None-Match", match, sizeof(match));
    if (pending && existed && strcmp(match, "*") == 0) {
        return api_send_error(req, 412, "A pending change is already waiting.");
    }
    uint8_t tlvs[TBR_TLVS_MAX];
    size_t len = 0;
    if (!body_to_tlvs(req, pending, tlvs, &len)) {
        return ESP_OK;
    }
    esp_err_t err = tbr_set_dataset_tlvs(pending, tlvs, len);
    if (err == ESP_ERR_INVALID_STATE) {
        return api_send_error(req, 409, "Switch Thread off before changing the active dataset.");
    }
    if (err != ESP_OK) {
        return api_send_error(req, 400, "That is not a valid dataset.");
    }
    return api_send(req, existed ? 200 : 201, NULL);
}

static esp_err_t delete_dataset(httpd_req_t *req, bool pending)
{
    esp_err_t err = tbr_erase_dataset(pending);
    if (err == ESP_ERR_INVALID_STATE) {
        return api_send_error(req, 409, "Switch Thread off first.");
    }
    return err == ESP_OK ? api_send(req, 200, NULL) : api_send_error(req, 500, "It could not be removed.");
}

static esp_err_t get_active(httpd_req_t *req) { return get_dataset(req, false); }
static esp_err_t get_pending(httpd_req_t *req) { return get_dataset(req, true); }
static esp_err_t put_active(httpd_req_t *req) { return put_dataset(req, false); }
static esp_err_t put_pending(httpd_req_t *req) { return put_dataset(req, true); }
static esp_err_t delete_active(httpd_req_t *req) { return delete_dataset(req, false); }
static esp_err_t delete_pending(httpd_req_t *req) { return delete_dataset(req, true); }

static const route_t ROUTES[] = {
    {HTTP_GET, "/api/actions", AUTH_OTBR, get_actions},
    {HTTP_GET, "/node/ba-id", AUTH_OTBR, get_ba_id},
    {HTTP_GET, "/node/ext-address", AUTH_OTBR, get_ext_address},
    {HTTP_GET, "/node/coprocessor/version", AUTH_OTBR, get_version},
    {HTTP_GET, "/node/state", AUTH_OTBR, get_state},
    {HTTP_PUT, "/node/state", AUTH_OTBR, put_state},
    {HTTP_DELETE, "/node", AUTH_OTBR, delete_node},
    {HTTP_GET, "/node/dataset/active", AUTH_OTBR, get_active},
    {HTTP_PUT, "/node/dataset/active", AUTH_OTBR, put_active},
    {HTTP_DELETE, "/node/dataset/active", AUTH_OTBR, delete_active},
    {HTTP_GET, "/node/dataset/pending", AUTH_OTBR, get_pending},
    {HTTP_PUT, "/node/dataset/pending", AUTH_OTBR, put_pending},
    {HTTP_DELETE, "/node/dataset/pending", AUTH_OTBR, delete_pending},
};

void otbr_rest_register(void)
{
    http_server_add_routes(ROUTES, sizeof(ROUTES) / sizeof(ROUTES[0]));
}
