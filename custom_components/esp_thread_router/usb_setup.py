# SPDX-License-Identifier: MPL-2.0
"""USB mode: finding the radio and setting up the OpenThread Border Router app for it.

Nothing is changed without the user choosing a port first, and an app that already
runs another radio is left alone.
"""

from __future__ import annotations

import asyncio
import logging
from dataclasses import dataclass, replace
from typing import Any

from aiohasupervisor import SupervisorError
from aiohasupervisor.models import AddonBoot, AddonsOptions

from homeassistant.components import usb
from homeassistant.components.hassio import AddonError, AddonInfo, AddonManager, AddonState, get_supervisor_client
from homeassistant.config_entries import SOURCE_HASSIO
from homeassistant.const import CONF_URL
from homeassistant.core import HomeAssistant
from homeassistant.helpers.aiohttp_client import async_get_clientsession

from .api import RouterError
from .const import OTBR_APP_SLUG, OTBR_DOMAIN, OTBR_REST_PORT
from .otbr_api import OtbrApi
from .usb_coordinator import radio_version

_LOGGER = logging.getLogger(__name__)

# The USB identity of the ESP32-C6's built-in USB connection. Other ESP32 boards share it.
ESPRESSIF_VID, ESPRESSIF_PID = "303A", "1001"
# How long the app gets to start and answer.
START_WAIT_S = 120
ASK_EVERY_S = 3


class NotOurRadio(RouterError):
    """The border router works, but with another radio."""


@dataclass
class Radio:
    """What a border router app told about itself."""

    url: str
    version: str
    border_agent: str


@dataclass
class Port:
    """A serial port that could be the radio."""

    path: str
    label: str
    used_by: str | None
    espressif: bool


def app_manager(hass: HomeAssistant) -> AddonManager:
    """Home Assistant's own helper for this app."""
    return AddonManager(hass, _LOGGER, "OpenThread Border Router", OTBR_APP_SLUG)


def app_url(hass: HomeAssistant, info: AddonInfo) -> str:
    """Where the app's API is. Home Assistant's own entry for the app knows best.

    Routers in the Wi-Fi network also have entries there; those are not the app.
    """
    for entry in hass.config_entries.async_entries(OTBR_DOMAIN):
        if entry.source == SOURCE_HASSIO and entry.data.get(CONF_URL):
            return str(entry.data[CONF_URL]).rstrip("/")
    return f"http://{info.hostname}:{OTBR_REST_PORT}"


async def check(hass: HomeAssistant, url: str) -> Radio:
    """Ask a border router who it is. Raises RouterError."""
    api = OtbrApi(async_get_clientsession(hass), url)
    node = await api.node()
    version = radio_version(await api.radio_version())
    if version is None:
        raise NotOurRadio("This border router uses another radio")
    await api.diagnostics()  # raises TooOld for an app without diagnostics
    return Radio(api.url, version, str(node.get("baId") or node["extAddress"]))


def _strings(value: Any):
    if isinstance(value, str):
        yield value
    elif isinstance(value, dict):
        for item in value.values():
            yield from _strings(item)
    elif isinstance(value, list):
        for item in value:
            yield from _strings(item)


def _used_by(hass: HomeAssistant, paths: set[str]) -> str | None:
    """The name of an integration that is set up with one of these paths."""
    for entry in hass.config_entries.async_entries():
        if paths.intersection(_strings(dict(entry.data))):
            return entry.title or entry.domain
    return None


async def ports(hass: HomeAssistant) -> list[Port]:
    """The serial ports of this machine, Espressif boards first."""
    found = []
    for device in await usb.async_scan_serial_ports(hass):
        if "://" in device.device:
            continue  # a port somewhere else in the network
        path = await hass.async_add_executor_job(usb.get_serial_by_id, device.device)
        paths = {path, device.device} | ({device.resolved_device} if device.resolved_device else set())
        espressif = (
            str(getattr(device, "vid", "")).upper() == ESPRESSIF_VID
            and str(getattr(device, "pid", "")).upper() == ESPRESSIF_PID
        )
        label = " ".join(part for part in (device.description, device.manufacturer) if part) or "Serial device"
        port = Port(path, f"{label} ({path})", _used_by(hass, paths), espressif)
        if port.used_by:
            port = replace(port, label=f"{port.label}, used by {port.used_by}")
        found.append(port)
    return sorted(found, key=lambda port: (bool(port.used_by), not port.espressif, port.path))


async def set_up_app(hass: HomeAssistant, path: str) -> Radio:
    """Install the app if needed, give it the port, start it and wait for the radio.

    Raises AddonError or RouterError.
    """
    manager = app_manager(hass)
    info = await manager.async_get_addon_info()
    if info.state is AddonState.NOT_INSTALLED:
        await manager.async_schedule_install_addon()
        info = await manager.async_get_addon_info()
    # Settings the user made (log level, firewall) stay as they are.
    await manager.async_set_addon_options(
        info.options | {"device": path, "flow_control": False, "baudrate": "460800"}
    )
    try:
        await get_supervisor_client(hass).addons.set_addon_options(
            OTBR_APP_SLUG, AddonsOptions(boot=AddonBoot.AUTO, watchdog=True)
        )
    except SupervisorError as error:
        raise AddonError(f"Could not switch on starting with Home Assistant: {error}") from error
    await manager.async_schedule_start_addon()

    info = await manager.async_get_addon_info()
    failure: RouterError = RouterError("The app did not answer")
    async with asyncio.timeout(START_WAIT_S + 30):
        for _ in range(int(START_WAIT_S / ASK_EVERY_S)):
            try:
                return await check(hass, app_url(hass, info))
            except NotOurRadio:
                raise
            except RouterError as error:
                failure = error
            await asyncio.sleep(ASK_EVERY_S)
    raise failure
