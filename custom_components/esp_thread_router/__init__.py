# SPDX-License-Identifier: MPL-2.0
"""ESP Thread Router: diagnostics and updates of the router in Home Assistant.

The Thread network itself is handled by Home Assistant's own "OpenThread Border
Router" integration. This one only adds what that one does not show.
"""

from __future__ import annotations

from homeassistant.const import CONF_HOST, CONF_PORT, CONF_TOKEN, Platform
from homeassistant.core import HomeAssistant
from homeassistant.helpers.aiohttp_client import async_get_clientsession

from .api import RouterApi
from .coordinator import RouterConfigEntry, RouterCoordinator

PLATFORMS = [Platform.SENSOR, Platform.UPDATE]


async def async_setup_entry(hass: HomeAssistant, entry: RouterConfigEntry) -> bool:
    """Set up one router."""
    api = RouterApi(
        async_get_clientsession(hass), entry.data[CONF_HOST], entry.data[CONF_PORT], entry.data[CONF_TOKEN]
    )
    coordinator = RouterCoordinator(hass, entry, api)
    await coordinator.async_config_entry_first_refresh()
    entry.runtime_data = coordinator
    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)
    return True


async def async_unload_entry(hass: HomeAssistant, entry: RouterConfigEntry) -> bool:
    """Remove one router."""
    return await hass.config_entries.async_unload_platforms(entry, PLATFORMS)
