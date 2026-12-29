# SPDX-License-Identifier: MPL-2.0
"""The web API of the OpenThread Border Router app, as far as USB mode needs it.

/node/dataset contains the network key. It is never asked for.
"""

from __future__ import annotations

import asyncio
from typing import Any

import aiohttp

from .api import RouterError

TIMEOUT = aiohttp.ClientTimeout(total=15)
JSON_API = "application/vnd.api+json"
# What a report about one router contains.
TYPES = ["extAddress", "rloc16", "mode", "route", "macCounters", "childTable", "children", "routerNeighbors"]


class TooOld(RouterError):
    """The app is too old to report diagnostics."""


class OtbrApi:
    """One border router."""

    def __init__(self, session: aiohttp.ClientSession, url: str, poll_s: float = 1) -> None:
        """url is like http://core-openthread-border-router:8081."""
        self._session = session
        self.url = url.rstrip("/")
        self._poll_s = poll_s

    async def _request(self, method: str, path: str, body: dict[str, Any] | None = None) -> Any:
        kind = JSON_API if path.startswith("/api/") else "application/json"
        headers = {"Accept": kind}
        if body is not None:
            headers["Content-Type"] = kind
        try:
            async with self._session.request(
                method, self.url + path, json=body, headers=headers, timeout=TIMEOUT, allow_redirects=False
            ) as response:
                if response.status == 404 and path.startswith("/api/"):
                    raise TooOld("Update the OpenThread Border Router app: it is too old for diagnostics")
                if response.status >= 300:
                    raise RouterError(f"The border router answered {response.status} to {path}")
                return await response.json(content_type=None)
        except (aiohttp.ClientError, asyncio.TimeoutError, ValueError) as error:
            raise RouterError(f"No answer from the border router: {type(error).__name__}") from error

    async def node(self) -> dict[str, Any]:
        """The border router itself: role, network name, addresses. No keys."""
        data = await self._request("GET", "/node")
        if not isinstance(data, dict) or not data.get("extAddress"):
            raise RouterError("Unexpected answer from the border router")
        return data

    async def radio_version(self) -> str:
        """The version text of the radio firmware."""
        data = await self._request("GET", "/node/coprocessor/version")
        return data if isinstance(data, str) else ""

    async def devices(self) -> dict[str, Any]:
        """The device list the app knows."""
        data = await self._request("GET", "/api/devices")
        return data if isinstance(data, dict) else {}

    async def diagnostics(self) -> dict[str, Any]:
        """All reports collected so far."""
        data = await self._request("GET", "/api/diagnostics")
        return data if isinstance(data, dict) else {}

    async def _run(self, kind: str, attributes: dict[str, Any]) -> str:
        """Start a task and wait until it ends. Returns how it ended."""
        answer = await self._request("POST", "/api/actions",
                                     {"data": [{"type": kind, "attributes": attributes}]})
        try:
            task = answer["data"][0]["id"]
        except (KeyError, IndexError, TypeError) as error:
            raise RouterError("The border router did not accept the request") from error
        for _ in range(int(attributes["timeout"] / self._poll_s) + 3):
            await asyncio.sleep(self._poll_s)
            state = await self._request("GET", f"/api/actions/{task}")
            status = (state.get("data") or {}).get("attributes", {}).get("status")
            if status in ("completed", "stopped", "failed"):
                return status
        return "stopped"

    async def ask(self, address: str, short: bool = False) -> bool:
        """Ask one router for a new report. Never used for sleeping devices.

        short: address is the short Thread address (rloc16). The border router has to be
        asked about itself that way: by its long address the app only finds it after it
        has collected the device list, which it cannot do while it is still joining.
        """
        attributes: dict[str, Any] = {"destination": address, "types": TYPES, "timeout": 10}
        if short:
            attributes["destinationType"] = "rloc"
        return await self._run("getNetworkDiagnosticTask", attributes) == "completed"

    async def refresh_devices(self) -> None:
        """Ask all routers who is there. They answer for their sleeping children."""
        await self._run("updateDeviceCollectionTask",
                        {"maxAge": 30, "maxRetries": 2, "deviceCount": 200, "timeout": 15})
