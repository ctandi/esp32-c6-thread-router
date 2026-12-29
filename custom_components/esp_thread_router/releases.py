# SPDX-License-Identifier: MPL-2.0
"""Which radio firmware is the newest. Only used in USB mode.

The radio board has no network connection of its own, so Home Assistant looks once a
day at the project's web page. Disabling the update entity stops that.
"""

from __future__ import annotations

from datetime import timedelta
import logging

import aiohttp
from awesomeversion import AwesomeVersion, AwesomeVersionException

from homeassistant.core import HomeAssistant
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.update_coordinator import DataUpdateCoordinator, UpdateFailed

from .const import DOMAIN, VERSIONS_URL

_LOGGER = logging.getLogger(__name__)


class RadioReleases(DataUpdateCoordinator[dict[str, str]]):
    """The "radio" part of versions.json: newest stable and beta version."""

    def __init__(self, hass: HomeAssistant) -> None:
        """Once a day, and only while something listens."""
        super().__init__(hass, _LOGGER, config_entry=None, name=f"{DOMAIN} releases",
                         update_interval=timedelta(hours=24))

    async def _async_update_data(self) -> dict[str, str]:
        try:
            async with async_get_clientsession(self.hass).get(
                VERSIONS_URL, timeout=aiohttp.ClientTimeout(total=30)
            ) as response:
                response.raise_for_status()
                radio = (await response.json(content_type=None)).get("radio") or {}
        except (aiohttp.ClientError, TimeoutError, ValueError, AttributeError) as error:
            raise UpdateFailed(f"Could not read the project's web page: {type(error).__name__}") from error
        return {channel: str(version) for channel, version in radio.items() if version}


def newest(releases: dict[str, str] | None, installed: str) -> str:
    """The version to offer. Test versions are only offered to those who run one."""
    best = installed
    channels = ("stable", "beta") if "-" in installed else ("stable",)
    for channel in channels:
        version = (releases or {}).get(channel)
        try:
            if version and AwesomeVersion(version) > AwesomeVersion(best):
                best = version
        except AwesomeVersionException:
            continue
    return best
