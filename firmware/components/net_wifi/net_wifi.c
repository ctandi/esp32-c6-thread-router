// SPDX-License-Identifier: MPL-2.0
#include "net_wifi.h"

#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "ping/ping_sock.h"
#include "backoff.h"
#include "events.h"

static const char *TAG = "net_wifi";

#define BIT_GOT_IP BIT0
#define BIT_FAILED BIT1

static esp_netif_t *s_sta;
static esp_netif_t *s_ap;
static EventGroupHandle_t s_events;
static SemaphoreHandle_t s_lock;
static esp_timer_handle_t s_retry_timer;
static net_wifi_ready_cb_t s_ready_cb;
static wifi_config_t s_config;
static volatile bool s_connected;
static volatile bool s_trying;
static bool s_has_ip4, s_has_ip6, s_ready_called, s_was_connected;
static uint32_t s_attempt, s_reconnects;
static uint8_t s_last_channel;
static char s_ip[16];

static void connect_now(bool known_channel)
{
    wifi_config_t cfg = s_config;
    cfg.sta.channel = known_channel ? s_last_channel : 0;
    cfg.sta.scan_method = known_channel && s_last_channel ? WIFI_FAST_SCAN : WIFI_ALL_CHANNEL_SCAN;
    cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_connect();
}

static void retry_timer_cb(void *arg)
{
    if (!s_trying) {
        connect_now(false);
    }
}

static void on_disconnected(const wifi_event_sta_disconnected_t *event)
{
    if (s_connected) {
        events_add("Wi-Fi connection lost (reason %u)", event->reason);
    }
    s_connected = false;
    s_has_ip4 = s_has_ip6 = false;
    s_ip[0] = 0;
    if (s_trying) {
        // While testing new credentials a few attempts are enough.
        ESP_LOGW(TAG, "Could not connect (Wi-Fi reason %u)", event->reason);
        if (++s_attempt >= 3) {
            xEventGroupSetBits(s_events, BIT_FAILED);
        } else {
            esp_wifi_connect();
        }
        return;
    }
    if (s_config.sta.ssid[0] == 0) {
        return;
    }
    s_attempt++;
    backoff_step_t step = backoff_step(s_attempt);
    if (step.delay_s == 0) {
        connect_now(step.known_channel);
    } else {
        esp_timer_stop(s_retry_timer);
        esp_timer_start_once(s_retry_timer, (uint64_t)step.delay_s * 1000000);
    }
}

#if CONFIG_ROUTER_TEST_WIFI_OUTAGE > 0
// Only for testing: 60 s after the first connection the network "disappears" for a while, by
// looking for a name that does not exist. The normal reconnect rules then have to find it again.
static void test_outage_step(void *arg)
{
    static char ssid[sizeof(s_config.sta.ssid)];
    static int step;
    static esp_timer_handle_t timer;
    if (timer == NULL) {
        const esp_timer_create_args_t args = {.callback = test_outage_step, .name = "test_outage"};
        ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
        esp_timer_start_once(timer, 60 * 1000000ULL);
        return;
    }
    if (step++ == 0) {
        ESP_LOGW(TAG, "Test: the Wi-Fi network is gone now");
        memcpy(ssid, s_config.sta.ssid, sizeof(ssid));
        memset(s_config.sta.ssid, 0, sizeof(s_config.sta.ssid));
        strcpy((char *)s_config.sta.ssid, "no-such-network-etr-test");
        esp_wifi_disconnect();
        esp_timer_start_once(timer, CONFIG_ROUTER_TEST_WIFI_OUTAGE * 1000000ULL);
    } else {
        ESP_LOGW(TAG, "Test: the Wi-Fi network is back");
        memcpy(s_config.sta.ssid, ssid, sizeof(ssid));
    }
}
#endif

static void maybe_ready(void)
{
    if (s_has_ip4 && s_has_ip6 && !s_ready_called && s_ready_cb) {
        s_ready_called = true;
        s_ready_cb();
#if CONFIG_ROUTER_TEST_WIFI_OUTAGE > 0
        test_outage_step(NULL);
#endif
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        on_disconnected(data);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        s_last_channel = ((wifi_event_sta_connected_t *)data)->channel;
        esp_netif_create_ip6_linklocal(s_sta);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        esp_ip4addr_ntoa(&e->ip_info.ip, s_ip, sizeof(s_ip));
        if (!s_connected && s_was_connected) {
            s_reconnects++;
            events_add("Wi-Fi connected again");
        }
        s_connected = true;
        s_was_connected = true;
        s_attempt = 0;
        s_has_ip4 = true;
        xEventGroupSetBits(s_events, BIT_GOT_IP);
        ESP_LOGI(TAG, "Address: %s", s_ip);
        maybe_ready();
    } else if (base == IP_EVENT && id == IP_EVENT_GOT_IP6) {
        const ip_event_got_ip6_t *e = data;
        if (e->esp_netif == s_sta) {
            s_has_ip6 = true;
            maybe_ready();
        }
    }
}

void net_wifi_init(const char *hostname)
{
    s_events = xEventGroupCreate();
    s_lock = xSemaphoreCreateMutex();
    s_sta = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(s_sta, hostname);

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));

    const esp_timer_create_args_t timer = {.callback = retry_timer_cb, .name = "wifi_retry"};
    ESP_ERROR_CHECK(esp_timer_create(&timer, &s_retry_timer));
}

static void set_credentials(const char *ssid, const char *password)
{
    memset(&s_config, 0, sizeof(s_config));
    strncpy((char *)s_config.sta.ssid, ssid, sizeof(s_config.sta.ssid));
    strncpy((char *)s_config.sta.password, password, sizeof(s_config.sta.password));
    s_config.sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    s_config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
}

void net_wifi_start(const char *ssid, const char *password, net_wifi_ready_cb_t on_ready)
{
    s_ready_cb = on_ready;
    set_credentials(ssid, password);
#if CONFIG_ROUTER_TEST_NO_WIFI
    // Only for testing: look for a name that does not exist.
    memset(s_config.sta.ssid, 0, sizeof(s_config.sta.ssid));
    strcpy((char *)s_config.sta.ssid, "no-such-network-etr-test");
#endif
    wifi_mode_t mode = WIFI_MODE_STA;
    esp_wifi_get_mode(&mode);
    ESP_ERROR_CHECK(esp_wifi_set_mode(s_ap ? WIFI_MODE_APSTA : WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    // Modem sleep lets the Thread radio have its turn (required for coexistence).
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
    if (ssid[0]) {
        connect_now(false);
    }
}

void net_wifi_start_ap(const char *ap_ssid)
{
    if (s_ap == NULL) {
        s_ap = esp_netif_create_default_wifi_ap();
    }
    wifi_config_t ap = {0};
    strncpy((char *)ap.ap.ssid, ap_ssid, sizeof(ap.ap.ssid));
    ap.ap.ssid_len = strlen(ap_ssid);
    ap.ap.channel = 1;
    ap.ap.max_connection = 2;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());
    events_add("Setup hotspot started");
}

void net_wifi_stop_ap(void)
{
    if (s_ap) {
        esp_wifi_set_mode(WIFI_MODE_STA);
        events_add("Setup hotspot stopped");
    }
}

bool net_wifi_is_connected(void)
{
    return s_connected;
}

esp_netif_t *net_wifi_sta_netif(void)
{
    return s_sta;
}

void net_wifi_get_info(wifi_info_t *out)
{
    memset(out, 0, sizeof(*out));
    out->connected = s_connected;
    out->reconnects = s_reconnects;
    strlcpy(out->ip, s_ip, sizeof(out->ip));
    wifi_ap_record_t ap;
    if (s_connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        out->rssi = ap.rssi;
        out->channel = ap.primary;
    }
}

bool net_wifi_try(const char *ssid, const char *password, uint32_t timeout_ms)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    wifi_config_t previous = s_config;
    esp_timer_stop(s_retry_timer);
    s_trying = true;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(500));
    set_credentials(ssid, password);
    s_attempt = 0;
    xEventGroupClearBits(s_events, BIT_GOT_IP | BIT_FAILED);
    esp_wifi_set_config(WIFI_IF_STA, &s_config);
    esp_wifi_connect();
    EventBits_t bits = xEventGroupWaitBits(s_events, BIT_GOT_IP | BIT_FAILED, pdTRUE, pdFALSE,
                                           pdMS_TO_TICKS(timeout_ms));
    bool ok = (bits & BIT_GOT_IP) != 0;
    s_trying = false;
    s_attempt = 0;
    if (!ok) {
        esp_wifi_disconnect();
        s_config = previous;
        if (s_config.sta.ssid[0]) {
            vTaskDelay(pdMS_TO_TICKS(500));
            connect_now(false);
        }
    }
    xSemaphoreGive(s_lock);
    return ok;
}

static int by_signal(const void *a, const void *b)
{
    return ((const wifi_ap_t *)b)->rssi - ((const wifi_ap_t *)a)->rssi;
}

int net_wifi_scan(wifi_ap_t *out, int max)
{
    wifi_scan_config_t scan = {0};
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) {
        return 0;
    }
    uint16_t found = NET_WIFI_SCAN_MAX;
    static wifi_ap_record_t records[NET_WIFI_SCAN_MAX];
    if (esp_wifi_scan_get_ap_records(&found, records) != ESP_OK) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < found && n < max; i++) {
        const char *ssid = (const char *)records[i].ssid;
        bool duplicate = ssid[0] == 0;
        for (int j = 0; j < n && !duplicate; j++) {
            duplicate = strcmp(out[j].ssid, ssid) == 0;
        }
        if (duplicate) {
            continue;
        }
        strlcpy(out[n].ssid, ssid, sizeof(out[n].ssid));
        out[n].rssi = records[i].rssi;
        out[n].secure = records[i].authmode != WIFI_AUTH_OPEN;
        n++;
    }
    qsort(out, n, sizeof(out[0]), by_signal);
    return n;
}

static esp_ping_handle_t s_ping;
static volatile uint32_t s_ping_failures;

static void on_ping_end(esp_ping_handle_t ping, void *arg)
{
    uint32_t received = 0;
    esp_ping_get_profile(ping, ESP_PING_PROF_REPLY, &received, sizeof(received));
    s_ping_failures = received ? 0 : s_ping_failures + 1;
}

void net_wifi_check_gateway(void)
{
    static uint32_t gateway;
    esp_netif_ip_info_t ip;
    if (!s_connected || esp_netif_get_ip_info(s_sta, &ip) != ESP_OK) {
        return;
    }
    if (s_ping && gateway != ip.gw.addr) {
        esp_ping_delete_session(s_ping);
        s_ping = NULL;
    }
    if (s_ping == NULL) {
        esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
        gateway = ip.gw.addr;
        config.target_addr.type = IPADDR_TYPE_V4;
        config.target_addr.u_addr.ip4.addr = gateway;
        config.count = 1;
        const esp_ping_callbacks_t callbacks = {.on_ping_end = on_ping_end};
        if (esp_ping_new_session(&config, &callbacks, &s_ping) != ESP_OK) {
            s_ping = NULL;
            return;
        }
    }
    esp_ping_start(s_ping);
}

bool net_wifi_gateway_ok(void)
{
    return s_ping_failures < 2;
}
