# SPDX-License-Identifier: MPL-2.0
"""USB mode: asks the OpenThread Border Router app every 30 seconds.

Only the border router's own values are asked that often. The other routers are asked
every 15 minutes and when the network map is opened. Sleeping devices are never asked:
the router they are attached to answers for them, so no battery is drained.
"""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass, field
import logging
import re
import time
from typing import Any

from homeassistant.config_entries import ConfigEntry
from homeassistant.const import EVENT_HOMEASSISTANT_STOP
from homeassistant.core import Event, HomeAssistant, callback
from homeassistant.helpers.storage import Store
from homeassistant.helpers.update_coordinator import DataUpdateCoordinator, UpdateFailed
from homeassistant.util import dt as dt_util

from . import usb_analysis as analysis
from .api import RouterError
from .const import DOMAIN, UPDATE_INTERVAL
from .otbr_api import OtbrApi

_LOGGER = logging.getLogger(__name__)

FULL_EVERY_S = 900
ATTACHED = ("leader", "router", "child")
# A sleeping device may miss a round or two without being gone.
GONE_AFTER = 3
NAME = "Thread radio"


def radio_version(text: str) -> str | None:
    """Our radio firmware starts its version text with "etr-radio-<version>/"."""
    found = re.match(r"etr-radio-([^/;\s]+)", text or "")
    return found.group(1) if found else None


@dataclass
class UsbData:
    """One round of answers, in the shapes of the Wi-Fi router's local API."""

    status: dict[str, Any] = field(default_factory=lambda: {"mode": "usb", "name": NAME, "values": {}})
    devices: dict[str, Any] = field(default_factory=lambda: {"neighbors": [], "hosts": []})
    topology: list[dict[str, Any]] = field(default_factory=list)
    thread: dict[str, Any] = field(default_factory=dict)

    @property
    def values(self) -> dict[str, Any]:
        """The values listed in docs/entities.md."""
        return self.status["values"]


class UsbCoordinator(DataUpdateCoordinator[UsbData]):
    """Holds the latest answers of one border router app."""

    model = "ESP32-C6 Thread radio (USB)"
    configuration_url = "homeassistant://esp-thread-radio"

    def __init__(self, hass: HomeAssistant, entry: ConfigEntry, api: OtbrApi) -> None:
        """Poll the given app."""
        super().__init__(hass, _LOGGER, config_entry=entry, name=DOMAIN, update_interval=UPDATE_INTERVAL)
        self.api = api
        self.data = UsbData()
        self.history = analysis.History()
        self.events: deque[dict[str, str]] = deque(maxlen=50)
        self._store: Store[dict[str, Any]] = Store(hass, 1, f"{DOMAIN}.history.{entry.entry_id}")
        self._window = analysis.Window()
        self._full_at = 0.0
        self._full_wanted = False
        self._lost_contact = False
        self._role: str | None = None
        self._seen: dict[str, int] = {}  # address -> rounds it was missing

    async def async_load(self) -> None:
        """Read the hourly values of before the restart."""
        self.history = analysis.History.from_dict(await self._store.async_load())

        @callback
        def save_on_stop(event: Event) -> None:
            self._store.async_delay_save(self.history.to_dict)

        self.config_entry.async_on_unload(self.hass.bus.async_listen(EVENT_HOMEASSISTANT_STOP, save_on_stop))

    async def async_save(self) -> None:
        """Keep the hourly values."""
        await self._store.async_save(self.history.to_dict())

    async def async_full_refresh(self) -> None:
        """Ask all routers now, for the network map."""
        self._full_wanted = True
        await self.async_request_refresh()

    def event(self, text: str) -> None:
        self.events.appendleft({"time": dt_util.utcnow().isoformat(timespec="seconds"), "text": text})

    async def _async_update_data(self) -> UsbData:
        try:
            data = await self._collect()
        except RouterError as error:
            if not self._lost_contact:
                self.event(f"Lost contact: {error}.")
                self._lost_contact = True
                self._window = analysis.Window()
            raise UpdateFailed(str(error)) from error
        if self._lost_contact:
            self.event("The border router app answers again.")
            self._lost_contact = False
        return data

    async def _collect(self) -> UsbData:
        node = await self.api.node()
        own = node["extAddress"]
        version_text = await self.api.radio_version()
        if node.get("state") not in ATTACHED:
            # Nothing can be asked and nothing is measured until Thread runs.
            return self._not_attached(node, version_text)
        now = time.monotonic()
        if self._full_wanted or now - self._full_at >= FULL_EVERY_S:
            self._full_wanted = False
            self._full_at = now
            await self._ask_routers(own)
        if not await self.api.ask(str(node.get("rloc16")), short=True):
            raise RouterError("The border router did not report about itself")
        reports = analysis.newest_by_address(await self.api.diagnostics())
        report = reports.get(own)
        if report is None:
            raise RouterError("The border router sent no report about itself")
        known = analysis.names(devices := await self.api.devices())
        return self._build(node, version_text, report, self._recent(reports, report), known, devices)

    def _not_attached(self, node: dict[str, Any], version_text: str) -> UsbData:
        role = str(node.get("state") or "")
        level, reason = analysis.health(role, None, 0, 0)
        self._events_for(role, [])
        self._full_at = 0.0  # look around as soon as it has joined
        values = {"health": level, "health_reason": reason, "thread_role": role,
                  "thread_network_name": node.get("networkName") or ""}
        return self._data(node, version_text, role, values)

    @staticmethod
    def _data(node: dict[str, Any], version_text: str, role: str, values: dict[str, Any],
              **pages: Any) -> UsbData:
        has_network = role not in ("disabled", "")
        return UsbData(
            status={"mode": "usb", "name": NAME, "version": radio_version(version_text),
                    "radio_version_text": version_text, "has_network": has_network, "values": values},
            thread={"mode": "usb", "available": True, "has_network": has_network, "enabled": role != "disabled",
                    "role": role, "network_name": node.get("networkName") or "",
                    "ext_pan_id": node.get("extPanId") or "", "address": node.get("extAddress"),
                    "pending_change": False},
            **pages,
        )

    async def _ask_routers(self, own: str) -> None:
        try:
            await self.api.refresh_devices()
            for item in (await self.api.devices()).get("data") or []:
                if item.get("id") != own and (item.get("attributes") or {}).get("role") in ("router", "leader"):
                    await self.api.ask(item["id"])
        except RouterError as error:
            # The values of the border router itself do not depend on this.
            _LOGGER.debug("Could not ask the other routers: %s", error)

    @staticmethod
    def _recent(reports: dict[str, dict[str, Any]], own: dict[str, Any]) -> dict[str, dict[str, Any]]:
        """Without reports of routers that have not answered for a long time."""
        newest = dt_util.parse_datetime(str(own.get("created")))
        if newest is None:
            return reports
        recent = {}
        for address, report in reports.items():
            created = dt_util.parse_datetime(str(report.get("created")))
            if created is None or (newest - created).total_seconds() < 2 * FULL_EVERY_S:
                recent[address] = report
        return recent

    def _build(self, node: dict[str, Any], version_text: str, report: dict[str, Any],
               reports: dict[str, dict[str, Any]], known: dict[str, str], devices: dict[str, Any]) -> UsbData:
        now = time.monotonic()
        current = analysis.counters(report)
        previous = self._window.samples[-1][1] if self._window.samples else None
        if not self._window.add(now, current):
            self.event("The border router app or the radio restarted.")
            previous = None
        window = self._window.delta()
        failed = analysis.failed_share(report)
        busy = analysis.percent(window.busy, window.sent + window.busy)
        role = str(node.get("state") or "")
        level, reason = analysis.health(role, failed, busy, window.sent)
        topology = analysis.topology(reports, node, known)
        neighbors = analysis.neighbors(report, known)
        self._events_for(role, neighbors)

        # Only the change since the last round goes into the hour.
        attempts = current.sent - previous.sent if previous else 0
        if self.history.add(time.time(), attempts, failed, current.busy - previous.busy if previous else 0):
            self.hass.async_create_task(self.async_save())

        own_router = next((router for router in topology if router["self"]), None)
        children = sum(len(router["children"]) for router in topology)
        values = {
            "health": level,
            "health_reason": reason,
            "failed_messages": failed,
            "channel_busy": busy,
            "damaged_frames": analysis.percent(window.damaged, window.received + window.damaged),
            "thread_role": role,
            "thread_network_name": node.get("networkName") or "",
            "network_devices": len(topology) - 1 + children if topology else None,
            "thread_neighbors": len(neighbors),
            "thread_children": len(own_router["children"]) if own_router else 0,
            "thread_routers": analysis.number(node.get("routerCount")),
            "radio_rx_frames": current.received,
            "radio_tx_frames": current.sent,
            "routed_in_packets": current.routed_in,
            "routed_out_packets": current.routed_out,
        }
        hosts = [
            {"name": (item.get("attributes") or {}).get("hostname"),
             "ip": (item.get("attributes") or {}).get("omrIpv6Address")}
            for item in devices.get("data") or []
            if (item.get("attributes") or {}).get("hostname")
        ]
        return self._data(node, version_text, role, values,
                          devices={"neighbors": neighbors, "hosts": hosts}, topology=topology)

    def _events_for(self, role: str, neighbors: list[dict[str, Any]]) -> None:
        if self._role is not None and role != self._role:
            self.event(f"Thread role is now {role}")
        first = self._role is None
        self._role = role
        present = {entry["address"]: entry for entry in neighbors}
        for address, entry in present.items():
            if address not in self._seen and not first:
                self.event(f"Device connected: {entry['name'] or address}")
            self._seen[address] = 0
        for address in list(self._seen):
            if address not in present:
                self._seen[address] += 1
                if self._seen[address] >= GONE_AFTER:
                    del self._seen[address]
                    self.event(f"Device no longer connected: {address}")
