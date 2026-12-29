# SPDX-License-Identifier: MPL-2.0
"""Asks the router for its values every 30 seconds."""

from __future__ import annotations

from dataclasses import dataclass
import logging
from typing import Any

from homeassistant.config_entries import ConfigEntry
from homeassistant.core import HomeAssistant
from homeassistant.exceptions import ConfigEntryAuthFailed
from homeassistant.helpers.update_coordinator import DataUpdateCoordinator, UpdateFailed

from .api import AuthError, RouterApi, RouterError
from .const import DOMAIN, UPDATE_INTERVAL

_LOGGER = logging.getLogger(__name__)

type RouterConfigEntry = ConfigEntry[RouterCoordinator]


@dataclass
class RouterData:
    """One round of answers."""

    status: dict[str, Any]
    update: dict[str, Any]

    @property
    def values(self) -> dict[str, Any]:
        """The values listed in docs/entities.md."""
        return self.status["values"]


class RouterCoordinator(DataUpdateCoordinator[RouterData]):
    """Holds the latest answers of one router."""

    model = "ESP32-C6 Thread border router"

    def __init__(self, hass: HomeAssistant, entry: RouterConfigEntry, api: RouterApi) -> None:
        """Poll the given router."""
        super().__init__(hass, _LOGGER, config_entry=entry, name=DOMAIN, update_interval=UPDATE_INTERVAL)
        self.api = api

    @property
    def configuration_url(self) -> str:
        """The router's web page."""
        return self.api.url

    async def _async_update_data(self) -> RouterData:
        try:
            return RouterData(await self.api.status(), await self.api.update_state())
        except AuthError as error:
            # Home Assistant then asks for the password again and we get a new token.
            raise ConfigEntryAuthFailed from error
        except RouterError as error:
            raise UpdateFailed(str(error)) from error
