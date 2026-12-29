# SPDX-License-Identifier: MPL-2.0
"""Offers new firmware. The router itself downloads and checks it."""

from __future__ import annotations

from typing import Any

from homeassistant.components.update import UpdateDeviceClass, UpdateEntity, UpdateEntityFeature
from homeassistant.core import HomeAssistant
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers.entity_platform import AddConfigEntryEntitiesCallback

from .api import RouterError
from .const import CONF_MODE, MODE_USB, WEB_PAGE
from .coordinator import RouterConfigEntry, RouterCoordinator
from .entity import RouterEntity
from .releases import RadioReleases, newest
from .usb_coordinator import UsbCoordinator

RELEASES = "https://github.com/ctandi/esp32-c6-thread-router/releases"


async def async_setup_entry(
    hass: HomeAssistant, entry: RouterConfigEntry, async_add_entities: AddConfigEntryEntitiesCallback
) -> None:
    """Create the update entity."""
    if entry.data.get(CONF_MODE) == MODE_USB:
        async_add_entities([RadioUpdate(entry.runtime_data, RadioReleases(hass))])
    else:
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


class RadioUpdate(RouterEntity, UpdateEntity):
    """The radio firmware in USB mode. Nothing can be installed from here."""

    _attr_device_class = UpdateDeviceClass.FIRMWARE
    _attr_name = "Radio firmware"
    _attr_release_url = WEB_PAGE
    _attr_release_summary = (
        "To install it, plug the board into a computer and use the web installer. "
        "Home Assistant cannot install it."
    )

    def __init__(self, coordinator: UsbCoordinator, releases: RadioReleases) -> None:
        """One per radio."""
        super().__init__(coordinator, "radio_firmware")
        self._releases = releases

    async def async_added_to_hass(self) -> None:
        """Only an enabled entity gets here, so only then is the web page asked."""
        await super().async_added_to_hass()
        self.async_on_remove(self._releases.async_add_listener(self.async_write_ha_state))
        self.coordinator.config_entry.async_create_background_task(
            self.hass, self._releases.async_refresh(), "radio firmware versions"
        )

    @property
    def installed_version(self) -> str | None:
        """What the app reports about the radio."""
        return self.coordinator.data.status.get("version")

    @property
    def latest_version(self) -> str | None:
        """The newest on the web page; the installed one if there is nothing newer."""
        installed = self.installed_version
        return newest(self._releases.data, installed) if installed else None
