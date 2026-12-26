// SPDX-License-Identifier: MPL-2.0
#include "board.h"

#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIN_BUTTON GPIO_NUM_9  // BOOT button on all ESP32-C6 boards

// Seeed Studio XIAO ESP32-C6
#define XIAO_PIN_LED GPIO_NUM_15  // lights up when low
#define XIAO_PIN_RF_SWITCH_ENABLE GPIO_NUM_3   // low enables the antenna switch
#define XIAO_PIN_RF_SWITCH_SELECT GPIO_NUM_14  // high selects the external antenna

#define TICK_MS 50

static bool s_has_led;
static volatile led_state_t s_led = LED_CONNECTING;
static board_button_cb_t s_on_button;

static void output(gpio_num_t pin, int level)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, level);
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
        if (s_has_led) {
            uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
            gpio_set_level(XIAO_PIN_LED, led_on(s_led, now_ms, held_ms) ? 0 : 1);
        }
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

void board_init(uint8_t board, bool external_antenna, board_button_cb_t on_button)
{
    s_on_button = on_button;
    if (board == 0) {
        s_has_led = true;
        output(XIAO_PIN_LED, 1);
        // Drive the antenna switch for both antennas instead of leaving its pins floating.
        output(XIAO_PIN_RF_SWITCH_ENABLE, 0);
        output(XIAO_PIN_RF_SWITCH_SELECT, external_antenna ? 1 : 0);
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
