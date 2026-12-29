# SPDX-License-Identifier: MPL-2.0
"""What all entities of a router have in common."""

from __future__ import annotations

from homeassistant.helpers.device_registry import DeviceInfo
from homeassistant.helpers.update_coordinator import CoordinatorEntity

from .const import DOMAIN, MANUFACTURER
from .coordinator import RouterCoordinator
from .usb_coordinator import UsbCoordinator


class RouterEntity(CoordinatorEntity[RouterCoordinator | UsbCoordinator]):
    """Belongs to the router's device."""

    _attr_has_entity_name = True

    def __init__(self, coordinator: RouterCoordinator | UsbCoordinator, key: str) -> None:
        """One value of one router."""
        super().__init__(coordinator)
        entry = coordinator.config_entry
        self._attr_unique_id = f"{entry.unique_id}_{key}"
        status = coordinator.data.status
        self._attr_device_info = DeviceInfo(
            identifiers={(DOMAIN, entry.unique_id)},
            name=status.get("name") or entry.title,
            manufacturer=MANUFACTURER,
            model=coordinator.model,
            sw_version=status.get("version"),
            configuration_url=coordinator.configuration_url,
        )
