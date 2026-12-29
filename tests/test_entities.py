# SPDX-License-Identifier: MPL-2.0
"""Sensors, the update entity and the diagnostics download."""

from pytest_homeassistant_custom_component.common import MockConfigEntry

from homeassistant.config_entries import ConfigEntryState
from homeassistant.core import HomeAssistant
from homeassistant.helpers import entity_registry as er

from custom_components.esp_thread_router.api import AuthError, RouterError
from custom_components.esp_thread_router.const import DOMAIN
from custom_components.esp_thread_router.diagnostics import async_get_config_entry_diagnostics
from custom_components.esp_thread_router.entities import ENTITIES


async def set_up(hass: HomeAssistant) -> MockConfigEntry:
    entry = MockConfigEntry(domain=DOMAIN, unique_id="a1b2c3", title="Thread Router",
                            data={"host": "192.0.2.10", "port": 80, "token": "token"})
    entry.add_to_hass(hass)
    await hass.config_entries.async_setup(entry.entry_id)
    await hass.async_block_till_done()
    return entry


async def test_entities(hass: HomeAssistant, router) -> None:
    entry = await set_up(hass)
    registry = er.async_get(hass)
    entities = er.async_entries_for_config_entry(registry, entry.entry_id)
    assert len(entities) == len([e for e in ENTITIES if "wifi" in e[-1]]) + 1
    assert hass.states.get("sensor.thread_router_health").state == "Good"
    assert hass.states.get("sensor.thread_router_lost_thread_messages").state == "0.3"
    update = hass.states.get("update.thread_router_firmware")
    assert update.state == "on"
    assert update.attributes["latest_version"] == "0.1.0"


async def test_install(hass: HomeAssistant, router) -> None:
    await set_up(hass)
    await hass.services.async_call("update", "install", {"entity_id": "update.thread_router_firmware"}, blocking=True)
    router["install"].assert_awaited_once()


async def test_router_off_at_start(hass: HomeAssistant, router) -> None:
    router["status"].side_effect = RouterError
    entry = await set_up(hass)
    assert entry.state is ConfigEntryState.SETUP_RETRY


async def test_refused_token_asks_again(hass: HomeAssistant, router) -> None:
    router["status"].side_effect = AuthError
    entry = await set_up(hass)
    assert entry.state is ConfigEntryState.SETUP_ERROR
    assert any(flow["context"]["source"] == "reauth" for flow in hass.config_entries.flow.async_progress())


async def test_diagnostics_are_redacted(hass: HomeAssistant, router) -> None:
    entry = await set_up(hass)
    text = str(await async_get_config_entry_diagnostics(hass, entry))
    for secret in ("192.0.2.10", "'token': 'token'", "secret-net"):
        assert secret not in text
