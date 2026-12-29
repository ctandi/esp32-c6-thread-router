# SPDX-License-Identifier: MPL-2.0
"""ESP Thread Router: diagnostics and updates of the router in Home Assistant.

The Thread network itself is handled by Home Assistant's own "OpenThread Border
Router" integration. This one only adds what that one does not show.

It knows two kinds of router: one that runs by itself in the Wi-Fi network, and a
board plugged into Home Assistant over USB as the radio of the border router app.
"""

from __future__ import annotations

from homeassistant.const import CONF_HOST, CONF_PORT, CONF_TOKEN, CONF_URL, Platform
from homeassistant.core import HomeAssistant
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.loader import async_get_integration

from .api import RouterApi
from .const import CONF_MODE, DOMAIN, MODE_USB
from .coordinator import RouterConfigEntry, RouterCoordinator
from .otbr_api import OtbrApi
from .panel import async_hide_panel, async_show_panel
from .usb_coordinator import UsbCoordinator

PLATFORMS = [Platform.SENSOR, Platform.UPDATE]


async def async_setup_entry(hass: HomeAssistant, entry: RouterConfigEntry) -> bool:
    """Set up one router."""
    if entry.data.get(CONF_MODE) == MODE_USB:
        usb = UsbCoordinator(hass, entry, OtbrApi(async_get_clientsession(hass), entry.data[CONF_URL]))
        await usb.async_load()
        # Also when the app is stopped: the entities then show "unavailable" instead of missing.
        await usb.async_refresh()
        entry.runtime_data = usb
        await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)
        await async_show_panel(hass, str((await async_get_integration(hass, DOMAIN)).version))
        return True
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
    unloaded = await hass.config_entries.async_unload_platforms(entry, PLATFORMS)
    if unloaded and entry.data.get(CONF_MODE) == MODE_USB:
        async_hide_panel(hass)
    return unloaded
