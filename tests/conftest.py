# SPDX-License-Identifier: MPL-2.0
"""Shared set-up for the integration's unit tests (tools/test_integration.sh)."""

from collections.abc import Generator
from unittest.mock import AsyncMock, patch

import pytest

INFO = {"product": "esp-thread-router", "id": "a1b2c3", "name": "Thread Router",
        "hostname": "thread-router-b2c3", "version": "0.1.0-beta.1", "password_set": True}
STATUS = {"name": "Thread Router", "version": "0.1.0-beta.1", "latest_version": "0.1.0",
          "update_available": True, "update_running": False, "update_progress": 0,
          "values": {"health": "Good", "health_reason": "No problems seen.", "lost_messages": 0.3,
                     "thread_devices": 3, "thread_channel": None, "thread_network_name": ""}}
UPDATE = {"notes": "Sample notes"}


@pytest.fixture(autouse=True)
def auto_enable_custom_integrations(enable_custom_integrations):
    """Let Home Assistant load custom_components."""


@pytest.fixture
def router() -> Generator[dict[str, AsyncMock]]:
    """Replaces every call to the router."""
    base = "custom_components.esp_thread_router.api.RouterApi."
    with (
        patch(base + "info", AsyncMock(return_value=dict(INFO))) as info,
        patch(base + "proves_identity", AsyncMock(return_value=True)) as proof,
        patch(base + "create_token", AsyncMock(return_value="new-token")) as create_token,
        patch(base + "status", AsyncMock(return_value=STATUS)) as status,
        patch(base + "update_state", AsyncMock(return_value=UPDATE)),
        patch(base + "install_update", AsyncMock()) as install,
        patch(base + "diagnostics", AsyncMock(return_value={"values": {"thread_network_name": "secret-net"}})),
    ):
        yield {"info": info, "proof": proof, "create_token": create_token, "status": status, "install": install}
