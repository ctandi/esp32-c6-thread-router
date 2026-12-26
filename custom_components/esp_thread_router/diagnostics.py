# SPDX-License-Identifier: MPL-2.0
"""The download for bug reports."""

from __future__ import annotations

from typing import Any

from homeassistant.components.diagnostics import async_redact_data
from homeassistant.const import CONF_HOST, CONF_TOKEN
from homeassistant.core import HomeAssistant

from .api import RouterError
from .coordinator import RouterConfigEntry

# The router leaves secrets out already. This also removes names and addresses.
REDACT = {CONF_HOST, CONF_TOKEN, "ip", "name", "thread_network_name", "ssid", "wifi_ssid", "hostname", "address"}


async def async_get_config_entry_diagnostics(hass: HomeAssistant, entry: RouterConfigEntry) -> dict[str, Any]:
    """Collect the router's diagnostic file and the last answers."""
    coordinator = entry.runtime_data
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
