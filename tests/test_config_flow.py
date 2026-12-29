# SPDX-License-Identifier: MPL-2.0
"""The setup dialog."""

from ipaddress import ip_address

import pytest
from pytest_homeassistant_custom_component.common import MockConfigEntry

from homeassistant.config_entries import SOURCE_USER, SOURCE_ZEROCONF
from homeassistant.core import HomeAssistant
from homeassistant.data_entry_flow import FlowResultType
from homeassistant.helpers.service_info.zeroconf import ZeroconfServiceInfo

from custom_components.esp_thread_router.api import AuthError, NoPasswordYet, NotARouter, RouterError, TooManyAttempts
from custom_components.esp_thread_router.const import DOMAIN

FOUND = ZeroconfServiceInfo(
    ip_address=ip_address("192.0.2.10"), ip_addresses=[ip_address("192.0.2.10")], port=80,
    hostname="thread-router-b2c3.local.", type="_esp-thread-router._tcp.local.",
    name="thread-router-b2c3._esp-thread-router._tcp.local.", properties={"id": "a1b2c3"},
)


async def start(hass: HomeAssistant, source: str, data=None):
    return await hass.config_entries.flow.async_init(DOMAIN, context={"source": source}, data=data)


async def by_address(hass: HomeAssistant):
    """"Add integration", then the choice "Router in my Wi-Fi"."""
    result = await start(hass, SOURCE_USER)
    assert result["type"] is FlowResultType.MENU
    return await next_step(hass, result, {"next_step_id": "wifi"})


async def next_step(hass: HomeAssistant, result, data):
    return await hass.config_entries.flow.async_configure(result["flow_id"], data)


async def test_by_address(hass: HomeAssistant, router) -> None:
    result = await by_address(hass)
    result = await next_step(hass, result, {"host": "http://thread-router-b2c3.local/", "port": 80})
    assert result["step_id"] == "password"
    result = await next_step(hass, result, {"password": "right password"})
    assert result["type"] is FlowResultType.CREATE_ENTRY
    assert result["data"] == {"host": "thread-router-b2c3.local", "port": 80, "token": "new-token"}
    assert "right password" not in str(result["data"])


async def test_found_on_the_network(hass: HomeAssistant, router) -> None:
    result = await start(hass, SOURCE_ZEROCONF, FOUND)
    assert result["step_id"] == "password"
    result = await next_step(hass, result, {"password": "right password"})
    assert result["type"] is FlowResultType.CREATE_ENTRY
    assert result["result"].unique_id == "a1b2c3"


async def test_known_router_with_a_new_address(hass: HomeAssistant, router) -> None:
    entry = MockConfigEntry(domain=DOMAIN, unique_id="a1b2c3", data={"host": "192.0.2.99", "port": 80, "token": "t"})
    entry.add_to_hass(hass)
    result = await start(hass, SOURCE_ZEROCONF, FOUND)
    assert result["reason"] == "already_configured"
    assert entry.data["host"] == "192.0.2.10"


async def test_stranger_with_a_known_id(hass: HomeAssistant, router) -> None:
    """Someone announces our router's ID from another address and cannot prove anything."""
    entry = MockConfigEntry(domain=DOMAIN, unique_id="a1b2c3", data={"host": "192.0.2.99", "port": 80, "token": "t"})
    entry.add_to_hass(hass)
    router["proof"].return_value = False
    result = await start(hass, SOURCE_ZEROCONF, FOUND)
    assert result["reason"] == "already_configured"
    assert entry.data["host"] == "192.0.2.99"


@pytest.mark.parametrize(
    ("error", "shown"),
    [(AuthError, "invalid_auth"), (TooManyAttempts, "too_many_attempts"),
     (NoPasswordYet, "no_password_yet"), (RouterError, "cannot_connect")],
)
async def test_password_problems(hass: HomeAssistant, router, error, shown) -> None:
    result = await by_address(hass)
    result = await next_step(hass, result, {"host": "192.0.2.10", "port": 80})
    router["create_token"].side_effect = error
    result = await next_step(hass, result, {"password": "some password"})
    assert result["errors"] == {"base": shown}
    router["create_token"].side_effect = None
    result = await next_step(hass, result, {"password": "right password"})
    assert result["type"] is FlowResultType.CREATE_ENTRY


@pytest.mark.parametrize(("error", "shown"), [(RouterError, "cannot_connect"), (NotARouter, "not_a_router")])
async def test_wrong_address(hass: HomeAssistant, router, error, shown) -> None:
    router["info"].side_effect = error
    result = await by_address(hass)
    result = await next_step(hass, result, {"host": "192.0.2.10", "port": 80})
    assert result["errors"] == {"base": shown}


async def test_log_in_again(hass: HomeAssistant, router) -> None:
    entry = MockConfigEntry(domain=DOMAIN, unique_id="a1b2c3", data={"host": "192.0.2.10", "port": 80, "token": "old"})
    entry.add_to_hass(hass)
    result = await entry.start_reauth_flow(hass)
    result = await next_step(hass, result, {"password": "right password"})
    assert result["reason"] == "reauth_successful"
    assert entry.data["token"] == "new-token"


async def test_log_in_again_at_another_router(hass: HomeAssistant, router) -> None:
    entry = MockConfigEntry(domain=DOMAIN, unique_id="ffffff", data={"host": "192.0.2.10", "port": 80, "token": "old"})
    entry.add_to_hass(hass)
    result = await entry.start_reauth_flow(hass)
    result = await next_step(hass, result, {"password": "right password"})
    assert result["reason"] == "wrong_router"
    router["create_token"].assert_not_called()
