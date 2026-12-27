// SPDX-License-Identifier: MPL-2.0
// Start-up order of the router.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_eventfd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/modem_lpcon_ll.h"
#include "hal/modem_syscon_ll.h"
#include "mdns.h"
#include "auth.h"
#include "board.h"
#include "captive_dns.h"
#include "diagnostics.h"
#include "events.h"
#include "http_server.h"
#include "mqtt_bridge.h"
#include "net_wifi.h"
#include "otbr_rest.h"
#include "provisioning.h"
#include "radio_tuner.h"
#include "settings.h"
#include "thread_br.h"
#include "updater.h"

static const char *TAG = "app";

#define HOTSPOT_MINUTES 10

static TaskHandle_t s_main_task;
static char s_hostname[24];
static char s_device_id[7];

static void restart_soon(void)
{
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static void on_button(button_action_t action)
{
    if (action == BUTTON_FACTORY) {
        settings_factory_reset();
    } else {
        static settings_t s;
        settings_get(&s);
        s.force_setup = true;
        settings_save(&s);
    }
    esp_restart();
}

static void on_wifi_ready(void)
{
    xTaskNotifyGive(s_main_task);
}

static bool integration_set_up(void)
{
    return auth_token_exists(AUTH_TOKEN_INTEGRATION);
}

// The hotspot is open to anyone nearby, so it does not stay on.
static void hotspot_timeout(void *arg)
{
    static settings_t s;
    settings_get(&s);
    net_wifi_stop_ap();
    if (s.wifi_ssid[0]) {
        esp_restart();  // back to the stored Wi-Fi and Thread
    }
}

static void start_mdns(const char *name)
{
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set(s_hostname));
    mdns_instance_name_set(name);
    mdns_txt_item_t txt[] = {{"id", s_device_id}, {"version", esp_app_get_description()->version}};
    mdns_service_add(NULL, "_esp-thread-router", "_tcp", 80, txt, 2);
    mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
}

static void start_hotspot(void)
{
    char ssid[24];
    snprintf(ssid, sizeof(ssid), "ThreadRouter-%s", s_device_id + 2);
    net_wifi_start_ap(ssid);
    captive_dns_start();
    const esp_timer_create_args_t args = {.callback = hotspot_timeout, .name = "hotspot"};
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_once(timer, HOTSPOT_MINUTES * 60 * 1000000ULL));
}

static void print_status(void)
{
    static diag_snapshot_t s;
    diag_get(&s);
    // Numbers only: this goes to the USB port and may be pasted into bug reports.
    printf("status uptime_s=%lu free=%lu lowest=%lu wifi=%d br=%d role=%d reset=%s\n", (unsigned long)s.uptime_s,
           (unsigned long)s.free_memory, (unsigned long)s.lowest_free_memory, s.wifi.connected, s.thread.br_running,
           (int)s.thread.role, diag_restart_reason());
}

// What the light should show while the router runs normally.
static led_state_t led_now(bool br_started)
{
    static update_status_t update;
    updater_get_status(&update);
    if (update.state == UPDATE_DOWNLOADING || update.state == UPDATE_RESTARTING) {
        return LED_UPDATING;
    }
    return br_started && net_wifi_is_connected() ? LED_RUNNING : LED_CONNECTING;
}

// Which board this is decides which pins may be driven.
static void select_board(settings_t *settings)
{
    board_inputs_t in = {.file = board_file_read(), .wifi_stored = settings->wifi_ssid[0] != 0};
    settings_get_board(&in.stored, &in.applied);
    board_choice_t choice = board_choose(in);
    if (settings_set_board((uint8_t)choice.board, choice.applied) != ESP_OK) {
        ESP_LOGW(TAG, "The board could not be stored");
    }
    settings_get(settings);
}

void app_main(void)
{
    // These would write the Wi-Fi name and nearby addresses to the USB log,
    // which people paste into bug reports.
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("wifi_init", ESP_LOG_WARN);

    // A restart by software resets the radio hardware, a reset over USB does not. It can then stay
    // stuck and find no Wi-Fi at all until power is removed. So reset it here on every start.
    modem_syscon_ll_reset_all(&MODEM_SYSCON);
    modem_lpcon_ll_reset_all(&MODEM_LPCON);

    s_main_task = xTaskGetCurrentTaskHandle();
    ESP_ERROR_CHECK(settings_init());
    static settings_t settings;
    settings_get(&settings);
    select_board(&settings);
    board_init(settings.board, settings.external_antenna, on_button);

    bool setup = settings.force_setup || settings.wifi_ssid[0] == 0;
    if (settings.force_setup) {
        settings.force_setup = false;  // only for this start
        settings_save(&settings);
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    const esp_vfs_eventfd_config_t eventfd = {.max_fds = 5};
    ESP_ERROR_CHECK(esp_vfs_eventfd_register(&eventfd));

    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    snprintf(s_device_id, sizeof(s_device_id), "%02x%02x%02x", mac[3], mac[4], mac[5]);
    snprintf(s_hostname, sizeof(s_hostname), "thread-router-%02x%02x", mac[4], mac[5]);
    start_mdns(settings.name);

    events_add("Started %s (%s)", esp_app_get_description()->version, diag_restart_reason());
    net_wifi_init(s_hostname);
    provisioning_start_improv(settings.name, setup ? restart_soon : NULL);

    // The hotspot and Thread cannot run at the same time.
    if (setup) {
        board_set_led(LED_SETUP);
        net_wifi_start(settings.wifi_ssid, settings.wifi_pass, NULL);
        start_hotspot();
    } else {
        ESP_ERROR_CHECK(tbr_start());
        net_wifi_start(settings.wifi_ssid, settings.wifi_pass, on_wifi_ready);
    }
    radio_tuner_init(!setup);
    diag_init();

    const http_server_config_t http = {.hostname = s_hostname, .device_id = s_device_id, .setup_mode = setup};
    if (http_server_start(&http) == ESP_OK) {
        http_server_set_extra_host(settings.extra_host);
        api_register();
        otbr_rest_register();
    }
    updater_init(http_server_running);
    if (!setup) {
        mqtt_bridge_init(s_device_id, integration_set_up);
    } else {
        ESP_LOGW(TAG, "Waiting for Wi-Fi setup over USB or the hotspot.");
    }

#if CONFIG_ROUTER_TEST_CRASH
    vTaskDelay(pdMS_TO_TICKS(5000));
    abort();
#endif

    bool br_started = false;
    for (uint32_t second = 1;; second++) {
        // Wake up when Wi-Fi is ready for the first time, or once a second for the light.
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) && !br_started && !setup) {
            br_started = tbr_start_border_router(net_wifi_sta_netif(), settings.name) == ESP_OK;
        }
        if (!setup) {
            board_set_led(led_now(br_started));
        }
        if (second % 60 == 0) {
            print_status();
        }
    }
}
