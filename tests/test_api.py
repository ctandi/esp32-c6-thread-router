# SPDX-License-Identifier: MPL-2.0
"""The HTTP client, against the pretend router."""

import sys
from pathlib import Path

import aiohttp
import pytest

from custom_components.esp_thread_router.api import AuthError, NoPasswordYet, RouterApi

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import mock_device  # noqa: E402


async def test_token_and_values(socket_enabled) -> None:
    server, router = mock_device.serve(port=0, password="test-password")
    port = server.server_address[1]
    try:
        async with aiohttp.ClientSession() as session:
            api = RouterApi(session, "127.0.0.1", port)
            with pytest.raises(AuthError):
                await api.create_token("wrong-password")
            token = await api.create_token("test-password")
            assert router.tokens["integration"] == token
            assert not router.sessions
            assert await RouterApi(session, "127.0.0.1", port, token).proves_identity()
            assert not await RouterApi(session, "127.0.0.1", port, "f" * 64).proves_identity()
            own = RouterApi(session, "127.0.0.1", port, token)
            assert (await own.status())["values"]["health"]
            assert "latest" in await own.update_state()
            router.tokens.clear()
            with pytest.raises(AuthError):
                await own.status()
    finally:
        server.shutdown()
        server.server_close()


async def test_no_password_yet(socket_enabled) -> None:
    server, _ = mock_device.serve(port=0, scenario="new")
    try:
        async with aiohttp.ClientSession() as session:
            with pytest.raises(NoPasswordYet):
                await RouterApi(session, "127.0.0.1", server.server_address[1]).create_token("anything-at-all")
    finally:
        server.shutdown()
        server.server_close()
