// SPDX-License-Identifier: MPL-2.0
#include "board.h"

#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";

#define PIN_BUTTON GPIO_NUM_9  // BOOT button on all ESP32-C6 boards

#define TICK_MS 50

// Colour LEDs are bright. The same value for all three colours is white in any colour order.
#define RGB_LEVEL 16

static const board_info_t *s_board;
static volatile led_state_t s_led = LED_CONNECTING;
static board_button_cb_t s_on_button;
static rmt_channel_handle_t s_rmt;
static rmt_encoder_handle_t s_encoder;

static void output(int pin, int level)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, level);
}

// The one-wire signal of WS2812 colour LEDs, made by the RMT peripheral.
static esp_err_t rgb_init(int pin)
{
    const rmt_tx_channel_config_t channel = {
        .gpio_num = pin,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,  // 0.1 microseconds
        .mem_block_symbols = 48,
        .trans_queue_depth = 2,
    };
    const rmt_bytes_encoder_config_t bytes = {
        .bit0 = {.level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9},
        .bit1 = {.level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3},
        .flags.msb_first = 1,
    };
    esp_err_t err = rmt_new_tx_channel(&channel, &s_rmt);
    if (err == ESP_OK) {
        err = rmt_new_bytes_encoder(&bytes, &s_encoder);
    }
    if (err == ESP_OK) {
        err = rmt_enable(s_rmt);
    }
    return err;
}

static void light(bool on)
{
    static int shown = -1;
    if (shown == on) {
        return;  // a colour LED keeps its colour, so only changes are sent
    }
    if (s_board->light == LIGHT_PLAIN) {
        gpio_set_level(s_board->light_pin, on ? s_board->light_on : !s_board->light_on);
    } else {
        static uint8_t colour[3];
        colour[0] = colour[1] = colour[2] = on ? RGB_LEVEL : 0;
        const rmt_transmit_config_t transmit = {0};
        if (rmt_transmit(s_rmt, s_encoder, colour, sizeof(colour), &transmit) != ESP_OK) {
            return;
        }
    }
    shown = on;
}

static void board_task(void *arg)
{
    uint32_t held_ms = 0;
    for (;;) {
        bool pressed = gpio_get_level(PIN_BUTTON) == 0;
        if (pressed) {
            held_ms += TICK_MS;
        } else if (held_ms > 0) {
            button_action_t action = button_action(held_ms);
            held_ms = 0;
            if (action != BUTTON_NONE && s_on_button) {
                s_on_button(action);
            }
        }
        if (s_board->light != LIGHT_NONE) {
            uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
            // Without a button action there is nothing to signal while it is held.
            light(led_on(s_led, now_ms, s_on_button ? held_ms : 0));
        }
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

int board_file_read(void)
{
    uint8_t data[BOARD_FILE_SIZE];
    if (esp_flash_read(NULL, data, BOARD_FILE_OFFSET, sizeof(data)) != ESP_OK) {
        return -1;
    }
    return board_file_parse(data, sizeof(data));
}

void board_init(uint8_t board, bool external_antenna, board_button_cb_t on_button)
{
    s_on_button = on_button;
    s_board = board_info(board);
    ESP_LOGI(TAG, "Board: %s", s_board->id);
    if (s_board->light != LIGHT_NONE) {
        if (s_board->light_power_pin >= 0) {
            output(s_board->light_power_pin, s_board->light_power_on);
        }
        if (s_board->light == LIGHT_PLAIN) {
            output(s_board->light_pin, !s_board->light_on);
        } else if (rgb_init(s_board->light_pin) != ESP_OK) {
            ESP_LOGW(TAG, "The status light could not be started");
            static board_info_t dark;
            dark = *s_board;
            dark.light = LIGHT_NONE;
            s_board = &dark;
        }
    }
    if (s_board->antenna_enable_pin >= 0) {
        // Drive the antenna switch for both antennas instead of leaving its pins floating.
        output(s_board->antenna_enable_pin, s_board->antenna_enable_level);
        output(s_board->antenna_select_pin,
               external_antenna ? s_board->antenna_external_level : !s_board->antenna_external_level);
    }
    gpio_config_t button = {
        .pin_bit_mask = 1ULL << PIN_BUTTON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&button);
    xTaskCreate(board_task, "board", 4096, NULL, 3, NULL);
}

void board_set_led(led_state_t state)
{
    s_led = state;
}
