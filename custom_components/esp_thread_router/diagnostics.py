# SPDX-License-Identifier: MPL-2.0
"""The download for bug reports."""

from __future__ import annotations

import time
from typing import Any

from homeassistant.components.diagnostics import async_redact_data
from homeassistant.const import CONF_HOST, CONF_TOKEN, CONF_URL
from homeassistant.core import HomeAssistant

from .api import RouterError
from .const import CONF_MODE, MODE_USB
from .coordinator import RouterConfigEntry

# The router leaves secrets out already. This also removes names and addresses.
REDACT = {CONF_HOST, CONF_TOKEN, "ip", "name", "thread_network_name", "ssid", "wifi_ssid", "hostname", "address"}
# USB mode never reads the network key. These are the names and addresses it does have.
REDACT_USB = REDACT | {CONF_URL, "network_name", "ext_pan_id"}


async def async_get_config_entry_diagnostics(hass: HomeAssistant, entry: RouterConfigEntry) -> dict[str, Any]:
    """Collect the router's diagnostic file and the last answers."""
    coordinator = entry.runtime_data
    if entry.data.get(CONF_MODE) == MODE_USB:
        data = coordinator.data
        return async_redact_data(
            {
                "entry": dict(entry.data),
                "answers": coordinator.last_update_success,
                "status": data.status,
                "thread": data.thread,
                "devices": data.devices,
                "topology": data.topology,
                "history": coordinator.history.export(time.time()),
                # Without the part after the colon, which names a device.
                "events": [{"time": e["time"], "text": e["text"].split(":")[0]} for e in coordinator.events],
            },
            REDACT_USB,
        )
    try:
        router = await coordinator.api.diagnostics()
    except RouterError as error:
        router = {"error": str(error)}
    return async_redact_data(
        {
            "entry": dict(entry.data),
            "status": coordinator.data.status,
            "update": coordinator.data.update,
            "router": router,
        },
        REDACT,
    )
