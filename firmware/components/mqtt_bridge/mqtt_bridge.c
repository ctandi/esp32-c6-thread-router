// SPDX-License-Identifier: MPL-2.0
#include "mqtt_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "mqtt_client.h"
#include "diagnostics.h"
#include "events.h"
#include "json_writer.h"
#include "settings.h"
#include "updater.h"

#define PUBLISH_EVERY_S 30
#define STATE_MAX 2048
#define DISCOVERY_MAX 12288

static const char *s_id;
static bool (*s_integration_set_up)(void);
static SemaphoreHandle_t s_lock;
static esp_mqtt_client_handle_t s_client;
static volatile bool s_connected;
static volatile bool s_announce;
static settings_t s_settings;  // the client keeps pointers into this
static char *s_ca;
static char s_availability[64], s_state_topic[64], s_update_topic[64], s_command_topic[72], s_config_topic[80];

#define ENTITY_AS_ROW(id, key, name, text, unit, class_, state, main_, off) \
    {key, name, unit, class_, state, main_, off},
static const struct {
    const char *key, *name, *unit, *device_class, *state_class;
    bool main, off;
} ENTITIES[] = {ENTITY_LIST(ENTITY_AS_ROW)};
#undef ENTITY_AS_ROW

static void publish(const char *topic, const char *data, bool retain)
{
    esp_mqtt_client_publish(s_client, topic, data, 0, 1, retain);
}

static void optional(jw_t *w, const char *key, const char *value)
{
    if (value[0]) {
        jw_str(w, key, value);
    }
}

static void send_discovery(void)
{
    if (s_integration_set_up && s_integration_set_up() && !s_settings.mqtt_force_discovery) {
        publish(s_config_topic, "", true);  // removes entities announced earlier
        return;
    }
    char *buffer = malloc(DISCOVERY_MAX);
    if (!buffer) {
        return;
    }
    const char *version = esp_app_get_description()->version;
    wifi_info_t wifi;
    net_wifi_get_info(&wifi);
    char unique[80], text[80];
    jw_t w;
    jw_init(&w, buffer, DISCOVERY_MAX);
    jw_object(&w, NULL);
    jw_object(&w, "dev");
    jw_array(&w, "ids");
    snprintf(unique, sizeof(unique), "esp_thread_router_%s", s_id);
    jw_str(&w, NULL, unique);
    jw_end_array(&w);
    jw_str(&w, "name", s_settings.name);
    jw_str(&w, "mf", "ESP Thread Router project");
    jw_str(&w, "mdl", "ESP32-C6 Thread border router");
    jw_str(&w, "sw", version);
    snprintf(text, sizeof(text), "http://%s/", wifi.ip);
    jw_str(&w, "cu", text);
    jw_end_object(&w);
    jw_object(&w, "o");
    jw_str(&w, "name", "esp-thread-router");
    jw_str(&w, "sw", version);
    jw_str(&w, "url", "https://github.com/ctandi/esp32-c6-thread-router");
    jw_end_object(&w);
    jw_str(&w, "availability_topic", s_availability);
    jw_object(&w, "cmps");
    for (size_t i = 0; i < ENTITY_COUNT; i++) {
        jw_object(&w, ENTITIES[i].key);
        jw_str(&w, "p", "sensor");
        jw_str(&w, "name", ENTITIES[i].name);
        snprintf(unique, sizeof(unique), "esp_thread_router_%s_%s", s_id, ENTITIES[i].key);
        jw_str(&w, "unique_id", unique);
        jw_str(&w, "state_topic", s_state_topic);
        snprintf(text, sizeof(text), "{{ value_json.%s }}", ENTITIES[i].key);
        jw_str(&w, "value_template", text);
        optional(&w, "unit_of_measurement", ENTITIES[i].unit);
        optional(&w, "device_class", ENTITIES[i].device_class);
        optional(&w, "state_class", ENTITIES[i].state_class);
        if (!ENTITIES[i].main) {
            jw_str(&w, "entity_category", "diagnostic");
        }
        if (ENTITIES[i].off) {
            jw_bool(&w, "enabled_by_default", false);
        }
        jw_end_object(&w);
    }
    jw_object(&w, "firmware");
    jw_str(&w, "p", "update");
    jw_str(&w, "name", "Firmware");
    snprintf(unique, sizeof(unique), "esp_thread_router_%s_firmware", s_id);
    jw_str(&w, "unique_id", unique);
    jw_str(&w, "device_class", "firmware");
    jw_str(&w, "state_topic", s_update_topic);
    jw_str(&w, "command_topic", s_command_topic);
    jw_str(&w, "payload_install", "install");
    jw_end_object(&w);
    jw_end_object(&w);
    jw_end_object(&w);
    if (!w.overflow) {
        publish(s_config_topic, buffer, true);
    }
    free(buffer);
}

static void build_state(char *buffer, size_t size)
{
    static diag_snapshot_t snapshot;
    diag_get(&snapshot);
    jw_t w;
    jw_init(&w, buffer, size);
    jw_object(&w, NULL);
    for (int i = 0; i < ENTITY_COUNT; i++) {
        diag_write_value(&w, ENTITIES[i].key, (entity_id_t)i, &snapshot);
    }
    jw_end_object(&w);
}

static void build_update(char *buffer, size_t size)
{
    static update_status_t u;
    updater_get_status(&u);
    jw_t w;
    jw_init(&w, buffer, size);
    jw_object(&w, NULL);
    jw_str(&w, "installed_version", u.current);
    jw_str(&w, "latest_version", u.available ? u.latest : u.current);
    jw_str(&w, "title", "ESP Thread Router");
    jw_str(&w, "release_url", "https://github.com/ctandi/esp32-c6-thread-router/releases");
    if (u.available) {
        char summary[256];
        snprintf(summary, sizeof(summary), "%.255s", u.notes);  // Home Assistant's limit
        jw_str(&w, "release_summary", summary);
    }
    jw_bool(&w, "in_progress", u.state == UPDATE_DOWNLOADING || u.state == UPDATE_RESTARTING);
    if (u.state == UPDATE_DOWNLOADING) {
        jw_int(&w, "update_percentage", u.progress);
    } else {
        jw_null(&w, "update_percentage");
    }
    jw_end_object(&w);
}

static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    if (id == MQTT_EVENT_CONNECTED) {
        s_connected = true;
        s_announce = true;
        esp_mqtt_client_subscribe(event->client, s_command_topic, 1);
        esp_mqtt_client_subscribe(event->client, "homeassistant/status", 1);
        events_add("MQTT connected");
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        if (s_connected) {
            events_add("MQTT connection lost");
        }
        s_connected = false;
    } else if (id == MQTT_EVENT_DATA) {
        bool command = event->topic_len == (int)strlen(s_command_topic) &&
                       memcmp(event->topic, s_command_topic, event->topic_len) == 0;
        if (command && event->data_len == 7 && memcmp(event->data, "install", 7) == 0 && !event->retain) {
            updater_install();
        } else if (!command && event->data_len == 6 && memcmp(event->data, "online", 6) == 0) {
            s_announce = true;  // Home Assistant restarted
        }
    }
}

static void publish_task(void *arg)
{
    static char state[STATE_MAX], last_state[STATE_MAX], update[640], last_update[640];
    uint32_t last_sent = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(3000));
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_client && s_connected) {
            uint32_t now = (uint32_t)(esp_timer_get_time() / 1000000);
            bool announce = s_announce;
            s_announce = false;
            if (announce) {
                publish(s_availability, "online", true);
                send_discovery();
                last_state[0] = last_update[0] = 0;
            }
            build_update(update, sizeof(update));
            if (strcmp(update, last_update) != 0) {
                publish(s_update_topic, update, true);
                strcpy(last_update, update);
            }
            if (announce || now - last_sent >= PUBLISH_EVERY_S) {
                build_state(state, sizeof(state));
                // Unchanged values are not sent again, to leave air for Thread.
                if (strcmp(state, last_state) != 0) {
                    publish(s_state_topic, state, true);
                    strcpy(last_state, state);
                    last_sent = now;
                }
            }
        }
        xSemaphoreGive(s_lock);
    }
}

void mqtt_bridge_apply(void)
{
    if (!s_lock) {
        return;  // not started, in setup mode
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_client) {
        if (s_connected) {
            publish(s_availability, "offline", true);
        }
        esp_mqtt_client_stop(s_client);
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
        s_connected = false;
    }
    free(s_ca);
    s_ca = NULL;
    settings_get(&s_settings);
    if (s_settings.mqtt_enabled && s_settings.mqtt_url[0]) {
        size_t len = 0;
        if (settings_get_blob("mqtt_ca", NULL, &len) == ESP_OK && len > 0 && len <= SETTINGS_CA_MAX) {
            s_ca = calloc(1, len + 1);
            if (s_ca && settings_get_blob("mqtt_ca", s_ca, &len) != ESP_OK) {
                free(s_ca);
                s_ca = NULL;
            }
        }
        esp_mqtt_client_config_t config = {
            .broker.address.uri = s_settings.mqtt_url,
            .credentials.username = s_settings.mqtt_user[0] ? s_settings.mqtt_user : NULL,
            .credentials.authentication.password = s_settings.mqtt_pass[0] ? s_settings.mqtt_pass : NULL,
            .session.last_will = {.topic = s_availability, .msg = "offline", .qos = 1, .retain = true},
            .network.reconnect_timeout_ms = 15000,
            .buffer.size = 1024,
            .task.stack_size = 6144,
        };
        if (s_ca) {
            config.broker.verification.certificate = s_ca;
        } else {
            config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
        }
        s_client = esp_mqtt_client_init(&config);
        if (s_client) {
            esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, on_mqtt, NULL);
            esp_mqtt_client_start(s_client);
        } else {
            events_add("MQTT address is not usable");
        }
    }
    xSemaphoreGive(s_lock);
}

bool mqtt_bridge_connected(void)
{
    return s_connected;
}

void mqtt_bridge_init(const char *device_id, bool (*integration_set_up)(void))
{
    s_id = device_id;
    s_integration_set_up = integration_set_up;
    s_lock = xSemaphoreCreateMutex();
    snprintf(s_availability, sizeof(s_availability), "esp-thread-router/%s/availability", device_id);
    snprintf(s_state_topic, sizeof(s_state_topic), "esp-thread-router/%s/state", device_id);
    snprintf(s_update_topic, sizeof(s_update_topic), "esp-thread-router/%s/update", device_id);
    snprintf(s_command_topic, sizeof(s_command_topic), "esp-thread-router/%s/update/install", device_id);
    snprintf(s_config_topic, sizeof(s_config_topic), "homeassistant/device/esp_thread_router_%s/config", device_id);
    xTaskCreate(publish_task, "mqtt_pub", 4096, NULL, 2, NULL);
    mqtt_bridge_apply();
}
