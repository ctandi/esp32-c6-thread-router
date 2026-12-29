// SPDX-License-Identifier: MPL-2.0
// USB mode: this board is only a Thread radio (OpenThread "RCP"). Home Assistant's
// OpenThread Border Router app runs the Thread network and reaches the radio over USB.
// Wi-Fi is not built in, so nothing shares the radio.
//
// Based on ESP-IDF's examples/openthread/ot_rcp (CC0).
#include <stdbool.h>
#include <stdint.h>
#include "board.h"
#include "esp_event.h"
#include "esp_openthread.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_eventfd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

// Home Assistant talks to the radio at least every half minute while Thread is running.
#define IN_USE_SECONDS 120

static volatile uint32_t s_heard_at;  // seconds since start, 0 = never

static uint32_t seconds(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000000) + 1;
}

// Called for everything that arrives over USB.
void __real_otPlatUartReceived(const uint8_t *buf, uint16_t len);
void __wrap_otPlatUartReceived(const uint8_t *buf, uint16_t len)
{
    s_heard_at = seconds();
    __real_otPlatUartReceived(buf, len);
}

// The board is chosen as in Wi-Fi mode, from the installer's board file or the stored
// setting. Settings are only read: they belong to Wi-Fi mode and must survive for the
// way back.
static void start_board(void)
{
    board_inputs_t in = {.file = board_file_read(), .applied = -1, .stored = -1};
    bool external_antenna = false;
    nvs_handle_t h;
    // A storage area that cannot be read is left as it is, never erased.
    if (nvs_flash_init() == ESP_OK && nvs_open(SETTINGS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        uint8_t v;
        if (nvs_get_u8(h, SETTINGS_KEY_BOARD, &v) == ESP_OK) {
            in.stored = v;
        }
        if (nvs_get_u8(h, SETTINGS_KEY_BOARD_FILE, &v) == ESP_OK) {
            in.applied = v;
        }
        if (nvs_get_u8(h, SETTINGS_KEY_ANTENNA, &v) == ESP_OK) {
            external_antenna = v != 0;
        }
        size_t len = 0;
        in.wifi_stored = nvs_get_str(h, SETTINGS_KEY_WIFI_NAME, NULL, &len) == ESP_OK && len > 1;
        nvs_close(h);
    }
    board_init((uint8_t)board_choose(in).board, external_antenna, NULL);
}

void app_main(void)
{
    // After plugging in, the USB connection of these chips sometimes stays deaf until the
    // program restarts once (ESP-IDF issue 17432). The second start has another reason.
    if (esp_reset_reason() == ESP_RST_POWERON) {
        esp_restart();
    }

    start_board();
    board_set_led(LED_CONNECTING);

    ESP_ERROR_CHECK(esp_event_loop_create_default());
    // One for the task queue, one for the radio.
    const esp_vfs_eventfd_config_t eventfd = {.max_fds = 2};
    ESP_ERROR_CHECK(esp_vfs_eventfd_register(&eventfd));

    // Both buffers must hold a whole message; the default of 256 bytes does not.
    static esp_openthread_config_t config = {
        .platform_config = {
            .radio_config = {.radio_mode = RADIO_MODE_NATIVE},
            .host_config = {
                .host_connection_mode = HOST_CONNECTION_MODE_RCP_USB,
                .host_usb_config = {.tx_buffer_size = 2048, .rx_buffer_size = 2048},
            },
            .port_config = {.storage_partition_name = "nvs", .netif_queue_size = 10, .task_queue_size = 10},
        },
    };
    ESP_ERROR_CHECK(esp_openthread_start(&config));

    for (;;) {
        uint32_t heard_at = s_heard_at;
        bool in_use = heard_at != 0 && seconds() - heard_at < IN_USE_SECONDS;
        board_set_led(in_use ? LED_RUNNING : LED_CONNECTING);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
