// SPDX-License-Identifier: MPL-2.0
// The radio driver calls this when Wi-Fi takes the radio during a Thread
// transmission. It reports the same error as a busy channel, so without this
// count the two cannot be told apart. The linker sends the calls here (see
// CMakeLists.txt); we only count and pass them on.
#include <stdint.h>
#include "esp_attr.h"
#include "radio_tuner.h"

static volatile uint32_t s_interrupted;

void __real_esp_coex_ieee802154_coex_break_notify(void);

void IRAM_ATTR __wrap_esp_coex_ieee802154_coex_break_notify(void)
{
    s_interrupted++;
    __real_esp_coex_ieee802154_coex_break_notify();
}

uint32_t radio_tuner_interrupted(void)
{
    return s_interrupted;
}
