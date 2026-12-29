# SPDX-License-Identifier: MPL-2.0
"""Setting up a router.

In the Wi-Fi network: found by itself or by address, then the admin password.
Over USB: the radio is chosen, then the border router app is set up for it.
"""

from __future__ import annotations

import asyncio
from collections.abc import Mapping
import logging
from typing import Any

import voluptuous as vol

from homeassistant.components.hassio import AddonError, AddonState
from homeassistant.config_entries import ConfigFlow, ConfigFlowResult
from homeassistant.const import CONF_DEVICE, CONF_HOST, CONF_PASSWORD, CONF_PORT, CONF_TOKEN, CONF_URL
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.hassio import is_hassio
from homeassistant.helpers.selector import (
    SelectOptionDict,
    SelectSelector,
    SelectSelectorConfig,
    SelectSelectorMode,
    TextSelector,
    TextSelectorConfig,
    TextSelectorType,
)
from homeassistant.helpers.service_info.zeroconf import ZeroconfServiceInfo

from . import usb_setup
from .api import AuthError, NoPasswordYet, NotARouter, RouterApi, RouterError, TooManyAttempts
from .const import CONF_MODE, DOMAIN, MODE_USB, OTBR_REST_PORT, WEB_PAGE
from .otbr_api import TooOld
from .usb_coordinator import NAME as USB_NAME

_LOGGER = logging.getLogger(__name__)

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
        self._device = ""
        self._task: asyncio.Task[usb_setup.Radio] | None = None
        self._radio: usb_setup.Radio | None = None
        self._failure = ""
        self._reason = "setup_failed"

    def _api(self) -> RouterApi:
        return RouterApi(async_get_clientsession(self.hass), self._host, self._port)

    async def async_step_user(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """Which kind of router."""
        return self.async_show_menu(step_id="user", menu_options=["wifi", "radio"])

    async def async_step_wifi(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """A router in the network, address typed in by hand."""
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
            step_id="wifi",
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

    # USB mode. (The step names "usb" and "hassio" are taken by Home Assistant.)

    async def async_step_radio(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """A radio plugged in over USB."""
        if not is_hassio(self.hass):
            return await self.async_step_address()
        try:
            info = await usb_setup.app_manager(self.hass).async_get_addon_info()
        except AddonError:
            return self.async_abort(reason="app_unknown")
        if info.state is AddonState.RUNNING:
            try:
                radio = await usb_setup.check(self.hass, usb_setup.app_url(self.hass, info))
            except usb_setup.NotOurRadio:
                return self.async_abort(reason="other_radio", description_placeholders={"web_page": WEB_PAGE})
            except TooOld:
                return self.async_abort(reason="app_too_old")
            except RouterError:
                return self.async_abort(reason="app_no_answer")
            return await self._create(radio)
        if info.state is not AddonState.NOT_INSTALLED:
            if info.state is not AddonState.NOT_RUNNING:
                return self.async_abort(reason="app_busy")
            # A stopped app that has a port may belong to another radio. Leave it alone.
            if info.options.get("device") or info.options.get("network_device"):
                return self.async_abort(reason="app_in_use")
        elif not info.available:
            return self.async_abort(reason="app_unavailable")
        return await self.async_step_port()

    async def async_step_port(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """Choose the port. Nothing is picked for the user."""
        errors: dict[str, str] = {}
        try:
            found = await usb_setup.ports(self.hass)
        except (KeyError, OSError):
            return self.async_abort(reason="no_ports")
        if not found:
            return self.async_abort(reason="no_ports")
        if user_input is not None:
            chosen = next((port for port in found if port.path == user_input[CONF_DEVICE]), None)
            if chosen is None:
                errors["base"] = "port_gone"
            elif chosen.used_by:
                errors["base"] = "port_in_use"
            else:
                self._device = chosen.path
                return await self.async_step_install()
        return self.async_show_form(
            step_id="port",
            data_schema=vol.Schema(
                {
                    vol.Required(CONF_DEVICE): SelectSelector(
                        SelectSelectorConfig(
                            options=[SelectOptionDict(value=port.path, label=port.label) for port in found],
                            mode=SelectSelectorMode.LIST,
                        )
                    )
                }
            ),
            errors=errors,
        )

    async def async_step_install(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """Set up the app while a progress display runs."""
        if self._task is None:
            self._task = self.hass.async_create_task(usb_setup.set_up_app(self.hass, self._device))
        if not self._task.done():
            return self.async_show_progress(
                step_id="install", progress_action="install", progress_task=self._task
            )
        try:
            self._radio = self._task.result()
        except usb_setup.NotOurRadio:
            self._reason = "wrong_firmware"
        except TooOld:
            self._reason = "app_too_old"
        except (AddonError, RouterError, TimeoutError) as error:
            _LOGGER.warning("Setting up the border router app failed: %s", error)
            self._failure = str(error) or type(error).__name__
        self._task = None
        return self.async_show_progress_done(next_step_id="installed")

    async def async_step_installed(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """The end of the progress display."""
        if self._radio is None:
            return self.async_abort(
                reason=self._reason,
                description_placeholders={"error": self._failure, "web_page": WEB_PAGE},
            )
        return await self._create(self._radio)

    async def async_step_address(self, user_input: dict[str, Any] | None = None) -> ConfigFlowResult:
        """Home Assistant without apps: a border router the user runs themselves."""
        errors: dict[str, str] = {}
        if user_input is not None:
            url = user_input[CONF_URL].strip().rstrip("/")
            if "://" not in url:
                url = f"http://{url}"
            try:
                radio = await usb_setup.check(self.hass, url)
            except usb_setup.NotOurRadio:
                errors["base"] = "other_radio"
            except TooOld:
                errors["base"] = "too_old"
            except (RouterError, ValueError):
                errors["base"] = "cannot_connect_app"
            else:
                return await self._create(radio)
        return self.async_show_form(
            step_id="address",
            data_schema=vol.Schema(
                {vol.Required(CONF_URL, default=f"http://localhost:{OTBR_REST_PORT}"): str}
            ),
            errors=errors,
        )

    async def _create(self, radio: usb_setup.Radio) -> ConfigFlowResult:
        await self.async_set_unique_id(f"usb_{radio.border_agent}")
        self._abort_if_unique_id_configured(updates={CONF_URL: radio.url})
        self._async_abort_entries_match({CONF_URL: radio.url})
        return self.async_create_entry(title=USB_NAME, data={CONF_MODE: MODE_USB, CONF_URL: radio.url})
