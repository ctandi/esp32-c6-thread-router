# SPDX-License-Identifier: MPL-2.0
"""Offers new firmware. The router itself downloads and checks it."""

from __future__ import annotations

from typing import Any

from homeassistant.components.update import UpdateDeviceClass, UpdateEntity, UpdateEntityFeature
from homeassistant.core import HomeAssistant
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers.entity_platform import AddConfigEntryEntitiesCallback

from .api import RouterError
from .coordinator import RouterConfigEntry, RouterCoordinator
from .entity import RouterEntity

RELEASES = "https://github.com/ctandi/esp32-c6-thread-router/releases"


async def async_setup_entry(
    hass: HomeAssistant, entry: RouterConfigEntry, async_add_entities: AddConfigEntryEntitiesCallback
) -> None:
    """Create the update entity."""
    async_add_entities([RouterUpdate(entry.runtime_data)])


class RouterUpdate(RouterEntity, UpdateEntity):
    """The router's firmware."""

    _attr_device_class = UpdateDeviceClass.FIRMWARE
    _attr_supported_features = UpdateEntityFeature.INSTALL | UpdateEntityFeature.PROGRESS
    _attr_name = "Firmware"
    _attr_release_url = RELEASES

    def __init__(self, coordinator: RouterCoordinator) -> None:
        """One per router."""
        super().__init__(coordinator, "firmware")

    @property
    def installed_version(self) -> str | None:
        """What runs now."""
        return self.coordinator.data.status.get("version")

    @property
    def latest_version(self) -> str | None:
        """What the router found; the installed version if there is nothing newer."""
        return self.coordinator.data.status.get("latest_version") or self.installed_version

    def version_is_newer(self, latest_version: str, installed_version: str) -> bool:
        """The router already decided this; it only reports newer versions."""
        return latest_version != installed_version

    @property
    def release_summary(self) -> str | None:
        """Short release notes."""
        return self.coordinator.data.update.get("notes") or None

    @property
    def in_progress(self) -> bool:
        """True while downloading or restarting."""
        return bool(self.coordinator.data.status.get("update_running"))

    @property
    def update_percentage(self) -> int | None:
        """Download progress."""
        return self.coordinator.data.status.get("update_progress") if self.in_progress else None

    async def async_install(self, version: str | None, backup: bool, **kwargs: Any) -> None:
        """Tell the router to install."""
        try:
            await self.coordinator.api.install_update()
        except RouterError as error:
            raise HomeAssistantError(f"The router did not start the update: {error}") from error
        await self.coordinator.async_request_refresh()
