# SPDX-License-Identifier: MPL-2.0
"""USB mode: the sidebar entry "Thread radio".

It shows the same pages as the router's web interface. The page files contain no data.
The data comes over Home Assistant's own connection, to administrators only.
"""

from __future__ import annotations

from pathlib import Path
import time
from typing import Any

import voluptuous as vol

from homeassistant.components import frontend, panel_custom, websocket_api
from homeassistant.components.http import StaticPathConfig
from homeassistant.config_entries import ConfigEntryState
from homeassistant.core import HomeAssistant, callback

from .const import CONF_MODE, DOMAIN, MODE_USB
from .otbr_api import TooOld
from .usb_coordinator import NAME, UsbCoordinator

PANEL_PATH = "esp-thread-radio"
STATIC_URL = "/esp_thread_router_static"
HERE = Path(__file__).parent
_REGISTERED = f"{DOMAIN}_panel_files"


def _coordinator(hass: HomeAssistant) -> UsbCoordinator | None:
    for entry in hass.config_entries.async_entries(DOMAIN):
        if entry.data.get(CONF_MODE) == MODE_USB and entry.state is ConfigEntryState.LOADED:
            return entry.runtime_data
    return None


async def async_show_panel(hass: HomeAssistant, version: str) -> None:
    """Add the sidebar entry."""
    if _REGISTERED not in hass.data:
        hass.data[_REGISTERED] = True
        websocket_api.async_register_command(hass, _data)
        if "http" in hass.config.components:
            await hass.http.async_register_static_paths(
                [
                    StaticPathConfig(f"{STATIC_URL}/panel.js", str(HERE / "frontend" / "panel.js"), False),
                    StaticPathConfig(f"{STATIC_URL}/pages", str(HERE / "www"), False),
                ]
            )
    if "frontend" in hass.config.components and PANEL_PATH not in hass.data.get(frontend.DATA_PANELS, {}):
        await panel_custom.async_register_panel(
            hass,
            frontend_url_path=PANEL_PATH,
            webcomponent_name="esp-thread-radio-panel",
            sidebar_title=NAME,
            sidebar_icon="mdi:access-point-network",
            # A new version must not be answered from the browser's cache.
            module_url=f"{STATIC_URL}/panel.js?v={version}",
            require_admin=True,
        )


@callback
def async_hide_panel(hass: HomeAssistant) -> None:
    """Remove the sidebar entry."""
    if "frontend" in hass.config.components:
        frontend.async_remove_panel(hass, PANEL_PATH, warn_if_unknown=False)


@websocket_api.websocket_command(
    {
        vol.Required("type"): f"{DOMAIN}/usb",
        vol.Required("path"): vol.In(
            ["info", "session", "status", "devices", "topology", "history", "events", "thread"]
        ),
        vol.Optional("method", default="GET"): vol.In(["GET", "POST"]),
    }
)
@websocket_api.require_admin
@websocket_api.async_response
async def _data(hass: HomeAssistant, connection: websocket_api.ActiveConnection, msg: dict[str, Any]) -> None:
    """What the router's local API answers, for the pages in the sidebar."""
    coordinator = _coordinator(hass)
    if coordinator is None:
        connection.send_error(msg["id"], "not_set_up", "No radio is set up.")
        return
    path, data = msg["path"], coordinator.data
    if path == "info":
        answer: Any = {"mode": "usb", "name": NAME, "version": data.status.get("version") or "",
                       "hostname": "", "password_set": True, "wifi_setup": False}
    elif path == "session":
        answer = {"csrf": ""}
    elif path == "history":
        answer = coordinator.history.export(time.time())
    elif path == "events":
        answer = {"events": list(coordinator.events)}
    elif not coordinator.last_update_success:
        cause = getattr(coordinator.last_exception, "__cause__", None)
        connection.send_error(
            msg["id"], "no_answer",
            "The OpenThread Border Router app is too old for diagnostics. Update it under Settings, Apps."
            if isinstance(cause, TooOld) else
            "The OpenThread Border Router app does not answer. Look under Settings, Apps, whether it "
            "is running, and whether the radio is plugged in. This page keeps trying.",
        )
        return
    elif path == "topology":
        if msg["method"] == "POST":
            await coordinator.async_full_refresh()
            answer = {}
        else:
            answer = {"running": False, "complete": True, "routers": data.topology}
    else:
        answer = {"status": data.status, "devices": data.devices, "thread": data.thread}[path]
    connection.send_result(msg["id"], answer)
