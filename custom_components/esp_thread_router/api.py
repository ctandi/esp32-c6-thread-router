# SPDX-License-Identifier: MPL-2.0
"""The router's local API, as far as the integration needs it (docs/api.yaml)."""

from __future__ import annotations

import asyncio
import hashlib
import hmac
import ipaddress
import secrets
from typing import Any

import aiohttp

from .const import PRODUCT

TIMEOUT = aiohttp.ClientTimeout(total=20)
PROOF_CONTEXT = b"esp-thread-router identity v1"


class RouterError(Exception):
    """The router could not be reached or answered with something unexpected."""


class AuthError(RouterError):
    """The password or token was refused."""


class TooManyAttempts(RouterError):
    """The router slows down logins after wrong passwords."""


class NotARouter(RouterError):
    """Something answered, but it is not an ESP Thread Router."""


class NoPasswordYet(RouterError):
    """Nobody has set an admin password on the router yet."""


class RouterApi:
    """One router. After setup it is used with the integration's own token."""

    def __init__(self, session: aiohttp.ClientSession, host: str, port: int = 80, token: str | None = None) -> None:
        """Remember where the router is."""
        self._session = session
        self._host = host
        bracketed = f"[{host}]" if ":" in host else host
        self.url = f"http://{bracketed}" + ("" if port == 80 else f":{port}")
        self._token = token

    async def _request(
        self,
        method: str,
        path: str,
        *,
        json: dict[str, Any] | None = None,
        headers: dict[str, str] | None = None,
        anonymous: bool = False,
    ) -> tuple[Any, aiohttp.ClientResponse]:
        headers = dict(headers or {})
        if self._token and not anonymous:
            headers["Authorization"] = f"Bearer {self._token}"
        try:
            async with self._session.request(
                method,
                f"{self.url}/router/v1/{path}",
                json=json,
                headers=headers,
                timeout=TIMEOUT,
                allow_redirects=False,
            ) as response:
                if response.status == 401:
                    raise AuthError("The router refused the login")
                if response.status == 429:
                    raise TooManyAttempts("Too many attempts")
                if response.status >= 300:
                    raise RouterError(f"The router answered {response.status} to {path}")
                return await response.json(content_type=None), response
        except (aiohttp.ClientError, asyncio.TimeoutError, ValueError) as error:
            raise RouterError(f"No answer from the router: {type(error).__name__}") from error

    async def info(self) -> dict[str, Any]:
        """What is at this address. Needs no login."""
        data, _ = await self._request("GET", "info")
        if not isinstance(data, dict) or data.get("product") != PRODUCT or not data.get("id"):
            raise NotARouter("This is not an ESP Thread Router")
        return data

    async def proves_identity(self) -> bool:
        """True if what answers here is the router that issued our token.

        Anyone on the network can announce a router with a known ID. The token is not
        sent: the router proves that it holds the token's hash, and includes its own
        address, so passing the question on to the real router does not work.
        """
        if not self._token:
            return False
        try:
            address = ipaddress.ip_address(self._host.split("%")[0]).packed
            nonce = secrets.token_bytes(16)
            data, _ = await self._request("POST", "prove", json={"nonce": nonce.hex()}, anonymous=True)
            key = hashlib.sha256(self._token.encode()).digest()
            expected = hmac.new(key, PROOF_CONTEXT + nonce + address, hashlib.sha256).hexdigest()
            return hmac.compare_digest(expected, str(data["proof"]))
        except (RouterError, ValueError, KeyError, TypeError):
            return False

    async def create_token(self, password: str) -> str:
        """Log in with the admin password, create our own token and log out again.

        The password is used for this one call and is not kept.
        """
        if not (await self.info()).get("password_set"):
            raise NoPasswordYet("No admin password is set")
        data, response = await self._request("POST", "login", json={"password": password})
        cookie = response.cookies.get("session")
        if cookie is None:
            raise RouterError("The router sent no session")
        session = {"Cookie": f"session={cookie.value}", "X-CSRF-Token": data["csrf"]}
        try:
            data, _ = await self._request("POST", "tokens", json={"name": "integration"}, headers=session)
        finally:
            try:
                await self._request("POST", "logout", headers=session)
            except RouterError:
                pass  # the session ends by itself
        return data["token"]

    async def status(self) -> dict[str, Any]:
        """All values."""
        data, _ = await self._request("GET", "status")
        if not isinstance(data, dict) or not isinstance(data.get("values"), dict):
            raise RouterError("Unexpected answer to status")
        return data

    async def update_state(self) -> dict[str, Any]:
        """The updater: versions, release notes, progress."""
        data, _ = await self._request("GET", "update")
        return data

    async def install_update(self) -> None:
        """Install the version the router found."""
        await self._request("POST", "update/install")

    async def diagnostics(self) -> dict[str, Any]:
        """The router's own diagnostic file."""
        data, _ = await self._request("GET", "diagnostics")
        return data
