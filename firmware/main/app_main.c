// SPDX-License-Identifier: MPL-2.0
// Start-up order of the router.
#include <stdio.h>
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
#include "mdns.h"
#include "board.h"
#include "events.h"
#include "net_wifi.h"
#include "provisioning.h"
#include "settings.h"
#include "thread_br.h"

static const char *TAG = "app";

static TaskHandle_t s_main_task;
static char s_hostname[24];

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
        settings_t s;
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

static const char *reset_reason_name(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "power dip";
    case ESP_RST_USB: return "USB";
    default: return "other";
    }
}

static void print_status(void)
{
    tbr_state_t t;
    tbr_get_state(&t);
    wifi_info_t w;
    net_wifi_get_info(&w);
    printf("status uptime_s=%lld free=%lu lowest=%lu wifi=%d br=%d role=%d reset=%s\n",
           esp_timer_get_time() / 1000000, (unsigned long)esp_get_free_heap_size(),
           (unsigned long)esp_get_minimum_free_heap_size(), w.connected, t.br_running, (int)t.role,
           reset_reason_name());
}

void app_main(void)
{
    // These would write the Wi-Fi name and nearby addresses to the USB log,
    // which people paste into bug reports.
    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("wifi_init", ESP_LOG_WARN);

    s_main_task = xTaskGetCurrentTaskHandle();
    ESP_ERROR_CHECK(settings_init());
    static settings_t settings;
    settings_get(&settings);
    board_init(settings.board, settings.external_antenna, on_button);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    const esp_vfs_eventfd_config_t eventfd = {.max_fds = 5};
    ESP_ERROR_CHECK(esp_vfs_eventfd_register(&eventfd));

    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    snprintf(s_hostname, sizeof(s_hostname), "thread-router-%02x%02x", mac[4], mac[5]);
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set(s_hostname));
    mdns_instance_name_set(settings.name);

    events_add("Started %s (%s)", esp_app_get_description()->version, reset_reason_name());
    net_wifi_init(s_hostname);

    bool setup = settings.force_setup || settings.wifi_ssid[0] == 0;
    provisioning_start_improv(settings.name, setup ? restart_soon : NULL);

    if (setup) {
        board_set_led(LED_SETUP);
        net_wifi_start("", "", NULL);
        ESP_LOGW(TAG, "No Wi-Fi yet. Waiting for setup over USB.");
    } else {
        ESP_ERROR_CHECK(tbr_start());
        net_wifi_start(settings.wifi_ssid, settings.wifi_pass, on_wifi_ready);
    }

    bool br_started = false;
    for (;;) {
        // Wake up when Wi-Fi is ready for the first time, or once a minute.
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(60000)) && !br_started && !setup) {
            br_started = tbr_start_border_router(net_wifi_sta_netif(), settings.name) == ESP_OK;
            if (br_started) {
                board_set_led(LED_RUNNING);
            }
        }
        print_status();
    }
}
