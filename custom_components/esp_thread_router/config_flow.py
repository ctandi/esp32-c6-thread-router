# SPDX-License-Identifier: MPL-2.0
"""Setting up a router: found by itself or by address, then the admin password."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

import voluptuous as vol

from homeassistant.config_entries import ConfigFlow, ConfigFlowResult
from homeassistant.const import CONF_HOST, CONF_PASSWORD, CONF_PORT, CONF_TOKEN
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.selector import TextSelector, TextSelectorConfig, TextSelectorType
from homeassistant.helpers.service_info.zeroconf import ZeroconfServiceInfo

from .api import AuthError, NoPasswordYet, NotARouter, RouterApi, RouterError, TooManyAttempts
from .const import DOMAIN

PASSWORD_FIELD = TextSelector(TextSelectorConfig(type=TextSelectorType.PASSWORD))
ERRORS = {
    AuthError: "invalid_auth",
    TooManyAttempts: "too_many_attempts",
    NotARouter: "not_a_router",
    NoPasswordYet: "no_password_yet",
}


class RouterConfigFlow(ConfigFlow, domain=DOMAIN):
    """The setup dialog."""

    VERSION = 1

    def __init__(self) -> None:
        """Nothing known yet."""
        self._host = ""
        self._port = 80
        self._name = "ESP Thread Router"

    def _api(self) -> RouterApi:
        return RouterApi(async_get_clientsession(self.hass), self._host, self._port)

    async def async_step_user(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """Address typed in by hand."""
        errors: dict[str, str] = {}
        if user_input is not None:
            host = user_input[CONF_HOST].strip().removeprefix("http://").strip("/")
            self._host, self._port = host, user_input[CONF_PORT]
            try:
                info = await self._api().info()
            except RouterError as error:
                errors["base"] = ERRORS.get(type(error), "cannot_connect")
            else:
                await self.async_set_unique_id(info["id"])
                self._abort_if_unique_id_configured(updates={CONF_HOST: host, CONF_PORT: self._port})
                self._name = info.get("name") or self._name
                return await self.async_step_password()
        return self.async_show_form(
            step_id="user",
            data_schema=vol.Schema(
                {vol.Required(CONF_HOST, default=self._host): str, vol.Required(CONF_PORT, default=self._port): int}
            ),
            errors=errors,
        )

    async def async_step_zeroconf(self, discovery_info: ZeroconfServiceInfo) -> ConfigFlowResult:
        """Found on the network."""
        self._host, self._port = discovery_info.host, discovery_info.port or 80
        try:
            info = await self._api().info()
        except RouterError:
            return self.async_abort(reason="cannot_connect")
        await self.async_set_unique_id(info["id"])
        # A router that got a new address keeps working. The announcement alone is not trusted:
        # the address only changes if the router there proves that it is the one we know.
        updates = None
        entry = self.hass.config_entries.async_entry_for_domain_unique_id(DOMAIN, info["id"])
        if entry and entry.data[CONF_HOST] != self._host:
            known = RouterApi(async_get_clientsession(self.hass), self._host, self._port, entry.data[CONF_TOKEN])
            if await known.proves_identity():
                updates = {CONF_HOST: self._host, CONF_PORT: self._port}
        self._abort_if_unique_id_configured(updates=updates)
        self._name = info.get("name") or self._name
        self.context["title_placeholders"] = {"name": f"{self._name} ({info.get('hostname', info['id'])})"}
        return await self.async_step_password()

    async def async_step_password(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """Exchange the admin password for a token of our own."""
        errors: dict[str, str] = {}
        if user_input is not None:
            try:
                token = await self._api().create_token(user_input[CONF_PASSWORD])
            except RouterError as error:
                errors["base"] = ERRORS.get(type(error), "cannot_connect")
            else:
                return self.async_create_entry(
                    title=self._name,
                    data={CONF_HOST: self._host, CONF_PORT: self._port, CONF_TOKEN: token},
                )
        return self.async_show_form(
            step_id="password",
            data_schema=vol.Schema({vol.Required(CONF_PASSWORD): PASSWORD_FIELD}),
            errors=errors,
            description_placeholders={"name": self._name, "host": self._host},
        )

    async def async_step_reauth(self, entry_data: Mapping[str, Any]) -> ConfigFlowResult:
        """The token no longer works, for example after a factory reset."""
        self._host, self._port = entry_data[CONF_HOST], entry_data[CONF_PORT]
        return await self.async_step_reauth_confirm()

    async def async_step_reauth_confirm(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """Ask for the password again."""
        errors: dict[str, str] = {}
        if user_input is not None:
            entry = self._get_reauth_entry()
            try:
                if (await self._api().info())["id"] != entry.unique_id:
                    return self.async_abort(reason="wrong_router")
                token = await self._api().create_token(user_input[CONF_PASSWORD])
            except RouterError as error:
                errors["base"] = ERRORS.get(type(error), "cannot_connect")
            else:
                return self.async_update_reload_and_abort(entry, data_updates={CONF_TOKEN: token})
        return self.async_show_form(
            step_id="reauth_confirm",
            data_schema=vol.Schema({vol.Required(CONF_PASSWORD): PASSWORD_FIELD}),
            errors=errors,
            description_placeholders={"host": self._host},
        )
