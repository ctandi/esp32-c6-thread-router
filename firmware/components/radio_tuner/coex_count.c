// SPDX-License-Identifier: MPL-2.0
// Counts what Wi-Fi cuts off on the shared radio. OpenThread only hears "channel
// not available" for a cut-off transmission, the same as for a busy channel, so
// without this count the two cannot be told apart. The linker sends the calls
// here (see CMakeLists.txt); we only count and pass them on.
#include <stdint.h>
#include "esp_attr.h"
#include "esp_ieee802154.h"
#include "radio_tuner.h"

static volatile uint32_t s_interrupted;
static volatile uint32_t s_breaks;

void __real_ieee802154_inner_transmit_failed(const uint8_t *frame, esp_ieee802154_tx_error_t error);
void __real_esp_coex_ieee802154_coex_break_notify(void);

// Every failed transmission of ours passes this driver function, with the reason. It is internal
// to ESP-IDF; if a new version renames it, the build fails at the __real_ reference.
void IRAM_ATTR __wrap_ieee802154_inner_transmit_failed(const uint8_t *frame, esp_ieee802154_tx_error_t error)
{
    if (error == ESP_IEEE802154_TX_ERR_COEXIST) {
        s_interrupted++;
    }
    __real_ieee802154_inner_transmit_failed(frame, error);
}

// The driver also calls this when Wi-Fi cuts off the short reply to a received
// message, which is no transmission of ours. It is only kept for bug reports.
void IRAM_ATTR __wrap_esp_coex_ieee802154_coex_break_notify(void)
{
    s_breaks++;
    __real_esp_coex_ieee802154_coex_break_notify();
}

uint32_t radio_tuner_interrupted(void)
{
    return s_interrupted;
}

uint32_t radio_tuner_breaks(void)
{
    return s_breaks;
}
