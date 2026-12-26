// SPDX-License-Identifier: MPL-2.0
// sources: components/board/board_logic.c
#include "board_logic.h"
#include "test.h"

int main(void)
{
    // A short press does nothing, so a bumped button is harmless.
    CHECK(button_action(100) == BUTTON_NONE);
    CHECK(button_action(4999) == BUTTON_NONE);
    CHECK(button_action(5000) == BUTTON_SETUP);
    CHECK(button_action(11999) == BUTTON_SETUP);
    CHECK(button_action(12000) == BUTTON_FACTORY);

    CHECK(led_on(LED_RUNNING, 10, 0));
    CHECK(!led_on(LED_RUNNING, 5000, 0));
    CHECK(led_on(LED_UPDATING, 12345, 0));
    CHECK(led_on(LED_SETUP, 0, 0) != led_on(LED_SETUP, 250, 0));
    CHECK(led_on(LED_CONNECTING, 0, 0) != led_on(LED_CONNECTING, 1000, 0));
    // While the button is held long enough for a factory reset the LED stays on.
    CHECK(led_on(LED_RUNNING, 5000, 12500));
    return TEST_DONE();
}
