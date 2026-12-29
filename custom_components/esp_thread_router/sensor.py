# SPDX-License-Identifier: MPL-2.0
"""One sensor per value in shared/entities.yaml."""

from __future__ import annotations

from homeassistant.components.sensor import SensorDeviceClass, SensorEntity, SensorStateClass
from homeassistant.const import EntityCategory
from homeassistant.core import HomeAssistant
from homeassistant.helpers.entity_platform import AddConfigEntryEntitiesCallback

from .const import CONF_MODE, MODE_WIFI
from .coordinator import RouterConfigEntry, RouterCoordinator
from .entities import ENTITIES
from .entity import RouterEntity


async def async_setup_entry(
    hass: HomeAssistant, entry: RouterConfigEntry, async_add_entities: AddConfigEntryEntitiesCallback
) -> None:
    """Create the sensors."""
    mode = entry.data.get(CONF_MODE, MODE_WIFI)
    async_add_entities(
        RouterSensor(entry.runtime_data, *description[:-1]) for description in ENTITIES if mode in description[-1]
    )


class RouterSensor(RouterEntity, SensorEntity):
    """One value."""

    def __init__(
        self,
        coordinator: RouterCoordinator,
        key: str,
        name: str,
        is_text: bool,
        unit: str | None,
        device_class: str | None,
        state_class: str | None,
        main: bool,
        off_by_default: bool,
    ) -> None:
        """Describe the value."""
        super().__init__(coordinator, key)
        self._key = key
        self._is_text = is_text
        self._attr_name = name
        self._attr_native_unit_of_measurement = unit
        self._attr_device_class = SensorDeviceClass(device_class) if device_class else None
        self._attr_state_class = SensorStateClass(state_class) if state_class else None
        self._attr_entity_category = None if main else EntityCategory.DIAGNOSTIC
        self._attr_entity_registry_enabled_default = not off_by_default

    @property
    def native_value(self) -> str | int | float | None:
        """The latest value; unknown when the router has none."""
        value = self.coordinator.data.values.get(self._key)
        if value is None or value == "":
            return None
        if self._is_text:
            return str(value)[:255]
        return value if isinstance(value, (int, float)) else None
