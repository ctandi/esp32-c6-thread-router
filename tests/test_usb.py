# SPDX-License-Identifier: MPL-2.0
"""USB mode, with the answers of a simulated border router (tools/usb_fixtures.py)."""

import json
from pathlib import Path
from unittest.mock import AsyncMock, MagicMock, patch

import pytest
from pytest_homeassistant_custom_component.common import MockConfigEntry
from pytest_homeassistant_custom_component.test_util.aiohttp import AiohttpClientMocker

from homeassistant.components.hassio import AddonInfo, AddonState
from homeassistant.components.usb import USBDevice
from homeassistant.config_entries import SOURCE_HASSIO, SOURCE_USER, ConfigEntryState
from homeassistant.core import HomeAssistant
from homeassistant.data_entry_flow import FlowResultType
from homeassistant.helpers import entity_registry as er

from custom_components.esp_thread_router import otbr_api, usb_analysis
from custom_components.esp_thread_router.const import DOMAIN, VERSIONS_URL
from custom_components.esp_thread_router.diagnostics import async_get_config_entry_diagnostics
from custom_components.esp_thread_router.entities import ENTITIES
from custom_components.esp_thread_router.releases import newest

FIXTURES = Path(__file__).parent / "fixtures" / "otbr"
URL = "http://core-openthread-border-router:8081"
OURS = "etr-radio-0.1.0-beta.4/0123abc; esp32c6; Dec 29 2026 12:00:00"
# What the app would answer if anyone asked for the network's keys. Nobody may.
NETWORK_KEY = "not-a-real-network-key-do-not-show-me"
USB_ENTITIES = [e for e in ENTITIES if "usb" in e[-1]]
BY_ID = "/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_0-if00"


def fixture(name: str):
    return json.loads((FIXTURES / f"{name}.json").read_text())


def app(mock: AiohttpClientMocker, version: str = OURS, reports=None, radio_version_url: str = URL) -> None:
    """A border router app that answers like the real one."""
    mock.clear_requests()
    mock.get(f"{URL}/node", json=fixture("node"))
    mock.get(f"{URL}/node/coprocessor/version", json=version)
    mock.get(f"{URL}/node/dataset/active", json={"NetworkKey": NETWORK_KEY})
    mock.get(f"{URL}/api/devices", json=fixture("devices"))
    mock.get(f"{URL}/api/diagnostics", json=reports or fixture("diagnostics"))
    mock.post(f"{URL}/api/actions", json={"data": [{"id": "task"}]})
    mock.get(f"{URL}/api/actions/task", json={"data": {"attributes": {"status": "completed"}}})
    mock.get(VERSIONS_URL, json={"radio": {"stable": None, "beta": "0.1.0-beta.5"}})


@pytest.fixture(autouse=True)
def quick_tasks(monkeypatch):
    """Do not wait a second between questions about a task."""
    monkeypatch.setattr(otbr_api.OtbrApi.__init__, "__defaults__", (0.01,))


async def set_up(hass: HomeAssistant) -> MockConfigEntry:
    entry = MockConfigEntry(domain=DOMAIN, unique_id="usb_test", title="Thread radio",
                            data={"mode": "usb", "url": URL})
    entry.add_to_hass(hass)
    await hass.config_entries.async_setup(entry.entry_id)
    await hass.async_block_till_done(wait_background_tasks=True)
    return entry


async def test_entities(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    app(aioclient_mock)
    entry = await set_up(hass)
    entities = er.async_entries_for_config_entry(er.async_get(hass), entry.entry_id)
    assert len(entities) == len(USB_ENTITIES) + 1
    assert hass.states.get("sensor.thread_radio_health").state == "Good"
    update = hass.states.get("update.thread_radio_radio_firmware")
    assert update.attributes["installed_version"] == "0.1.0-beta.4"
    assert update.attributes["latest_version"] == "0.1.0-beta.5"
    assert update.state == "on"
    assert not update.attributes["supported_features"]  # nothing can be installed from here


async def test_the_network_key_is_never_read(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker,
                                             hass_storage) -> None:
    app(aioclient_mock)
    entry = await set_up(hass)
    assert not [call for call in aioclient_mock.mock_calls if "dataset" in str(call[1])]
    everything = str(await async_get_config_entry_diagnostics(hass, entry))
    everything += str([state.as_dict() for state in hass.states.async_all()]) + str(hass_storage)
    everything += str(entry.runtime_data.data) + str(list(entry.runtime_data.events))
    assert NETWORK_KEY not in everything


async def test_diagnostics_are_redacted(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    app(aioclient_mock)
    entry = await set_up(hass)
    text = str(await async_get_config_entry_diagnostics(hass, entry))
    node = fixture("node")
    for secret in (URL, node["extAddress"], node["networkName"], node["extPanId"]):
        assert secret not in text


async def test_app_stopped(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    aioclient_mock.get(f"{URL}/node", exc=TimeoutError)
    aioclient_mock.get(VERSIONS_URL, json={})
    entry = await set_up(hass)
    assert entry.state is ConfigEntryState.LOADED
    assert hass.states.get("sensor.thread_radio_health").state == "unavailable"
    app(aioclient_mock)
    await entry.runtime_data.async_refresh()
    assert hass.states.get("sensor.thread_radio_health").state == "Good"
    assert entry.runtime_data.events[0]["text"] == "The border router app answers again."


async def test_app_too_old(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    aioclient_mock.get(f"{URL}/node", json=fixture("node"))
    aioclient_mock.get(f"{URL}/node/coprocessor/version", json=OURS)
    aioclient_mock.get(f"{URL}/api/devices", status=404)
    aioclient_mock.post(f"{URL}/api/actions", status=404)
    aioclient_mock.get(VERSIONS_URL, json={})
    entry = await set_up(hass)
    assert "too old" in str(entry.runtime_data.last_exception)


async def test_still_joining(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    app(aioclient_mock)
    aioclient_mock.clear_requests()
    aioclient_mock.get(f"{URL}/node", json=fixture("node") | {"state": "detached", "rloc16": "0xfffe"})
    aioclient_mock.get(f"{URL}/node/coprocessor/version", json=OURS)
    aioclient_mock.get(VERSIONS_URL, json={})
    await set_up(hass)
    assert hass.states.get("sensor.thread_radio_health").state == "Poor"
    assert hass.states.get("sensor.thread_radio_health_reason").state == "Still joining the Thread network."
    assert hass.states.get("sensor.thread_radio_thread_frames_sent").state == "unknown"
    assert not [call for call in aioclient_mock.mock_calls if call[0] == "POST"]


async def test_asks_itself_by_the_short_address(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    app(aioclient_mock)
    await set_up(hass)
    asked = [call[2]["data"][0]["attributes"] for call in aioclient_mock.mock_calls if call[0] == "POST"]
    own = [a for a in asked if a.get("destination") == fixture("node")["rloc16"]]
    assert own and own[0]["destinationType"] == "rloc"


async def test_counters_that_start_again(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    app(aioclient_mock)
    entry = await set_up(hass)
    reports = fixture("diagnostics")
    for item in reports["data"]:
        for key in item["attributes"].get("macCounters", {}):
            item["attributes"]["macCounters"][key] = 0
    app(aioclient_mock, reports=reports)
    await entry.runtime_data.async_refresh()
    assert any("restarted" in event["text"] for event in entry.runtime_data.events)
    assert entry.runtime_data.data.values["channel_busy"] == 0


async def test_history_is_written_once_an_hour(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker,
                                               hass_storage) -> None:
    app(aioclient_mock)
    with patch("custom_components.esp_thread_router.usb_coordinator.time.time", return_value=3600 * 500_000), \
         patch("custom_components.esp_thread_router.usb_coordinator.UsbCoordinator.async_save") as save:
        entry = await set_up(hass)
        await entry.runtime_data.async_refresh()
        await entry.runtime_data.async_refresh()
    assert save.call_count == 1


async def test_history_survives_a_restart(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker,
                                          hass_storage) -> None:
    app(aioclient_mock)
    entry = await set_up(hass)
    await hass.config_entries.async_unload(entry.entry_id)
    stored = hass_storage[f"{DOMAIN}.history.{entry.entry_id}"]["data"]
    await hass.config_entries.async_setup(entry.entry_id)
    await hass.async_block_till_done()
    assert entry.runtime_data.history.hours[0].start == stored["hours"][0]["start"]


async def test_disabled_update_entity_does_not_ask(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    app(aioclient_mock)
    er.async_get(hass).async_get_or_create("update", DOMAIN, "usb_test_radio_firmware",
                                           disabled_by=er.RegistryEntryDisabler.USER)
    await set_up(hass)
    assert not [call for call in aioclient_mock.mock_calls if str(call[1]) == VERSIONS_URL]


def test_which_version_is_offered() -> None:
    both = {"stable": "0.2.0", "beta": "0.3.0-beta.1"}
    assert newest(both, "0.1.0") == "0.2.0"  # no test versions for stable users
    assert newest(both, "0.2.0-beta.1") == "0.3.0-beta.1"
    assert newest({"beta": "0.1.0-beta.10"}, "0.1.0-beta.9") == "0.1.0-beta.10"
    assert newest({"stable": "0.1.0"}, "0.1.0-beta.4") == "0.1.0"
    assert newest(None, "0.1.0") == "0.1.0"
    assert newest({"stable": "nonsense"}, "0.1.0") == "0.1.0"


def test_hours_without_data_are_empty() -> None:
    history = usb_analysis.History()
    history.add(3600 * 100, 60, 2.0, 3)
    history.add(3600 * 103, 60, None, 0)
    rows = history.export(3600 * 103)["hours"]
    assert [row["lost"] for row in rows] == [2.0, None, None, None]


# The setup dialog

def info(state: AddonState = AddonState.NOT_INSTALLED, options=None) -> AddonInfo:
    return AddonInfo(available=True, hostname="core-openthread-border-router", options=options or {},
                     state=state, update_available=False, version="3.5.0")


@pytest.fixture
def supervisor():
    """Home Assistant OS: the app manager, the Supervisor and two serial ports."""
    manager = MagicMock()
    manager.async_get_addon_info = AsyncMock(return_value=info())
    for name in ("async_schedule_install_addon", "async_set_addon_options", "async_schedule_start_addon"):
        setattr(manager, name, AsyncMock())
    client = MagicMock()
    client.addons.set_addon_options = AsyncMock()
    ports = [
        USBDevice(device="/dev/ttyUSB0", vid="10C4", pid="EA60", serial_number="1",
                  manufacturer="Nabu Casa", description="Zigbee stick"),
        USBDevice(device="/dev/ttyACM0", vid="303A", pid="1001", serial_number="2",
                  manufacturer="Espressif", description="USB JTAG serial debug unit"),
    ]
    base = "custom_components.esp_thread_router."
    with (
        patch(base + "config_flow.is_hassio", return_value=True),
        patch(base + "usb_setup.app_manager", return_value=manager),
        patch(base + "usb_setup.get_supervisor_client", return_value=client),
        patch(base + "usb_setup.usb.async_scan_serial_ports", AsyncMock(return_value=ports)),
        patch(base + "usb_setup.usb.get_serial_by_id",
              side_effect=lambda path: BY_ID if path == "/dev/ttyACM0" else path),
        patch(base + "usb_setup.ASK_EVERY_S", 0.01),
        patch(base + "async_setup_entry", return_value=True),
    ):
        yield {"manager": manager, "client": client}


async def radio_flow(hass: HomeAssistant):
    result = await hass.config_entries.flow.async_init(DOMAIN, context={"source": SOURCE_USER})
    return await hass.config_entries.flow.async_configure(result["flow_id"], {"next_step_id": "radio"})


async def finish(hass: HomeAssistant, result):
    while result["type"] in (FlowResultType.SHOW_PROGRESS, FlowResultType.SHOW_PROGRESS_DONE):
        await hass.async_block_till_done()
        result = await hass.config_entries.flow.async_configure(result["flow_id"])
    return result


async def test_app_already_runs_our_radio(hass: HomeAssistant, aioclient_mock, supervisor) -> None:
    app(aioclient_mock)
    supervisor["manager"].async_get_addon_info.return_value = info(AddonState.RUNNING)
    result = await radio_flow(hass)
    assert result["type"] is FlowResultType.CREATE_ENTRY
    assert result["data"] == {"mode": "usb", "url": URL}
    supervisor["manager"].async_set_addon_options.assert_not_called()


async def test_address_comes_from_the_apps_entry(hass: HomeAssistant, aioclient_mock, supervisor) -> None:
    """Routers in the Wi-Fi network have entries there too. They are not the app."""
    MockConfigEntry(domain="otbr", source=SOURCE_USER, data={"url": "http://192.0.2.10:80"}).add_to_hass(hass)
    MockConfigEntry(domain="otbr", source=SOURCE_HASSIO, data={"url": URL}).add_to_hass(hass)
    app(aioclient_mock)
    supervisor["manager"].async_get_addon_info.return_value = info(AddonState.RUNNING)
    result = await radio_flow(hass)
    assert result["data"]["url"] == URL


async def test_app_runs_another_radio(hass: HomeAssistant, aioclient_mock, supervisor) -> None:
    app(aioclient_mock, version="SL-OPENTHREAD/2.4; EFR32")
    supervisor["manager"].async_get_addon_info.return_value = info(AddonState.RUNNING)
    result = await radio_flow(hass)
    assert result["reason"] == "other_radio"
    supervisor["manager"].async_set_addon_options.assert_not_called()


async def test_stopped_app_with_a_port_is_left_alone(hass: HomeAssistant, supervisor) -> None:
    supervisor["manager"].async_get_addon_info.return_value = info(
        AddonState.NOT_RUNNING, {"device": "/dev/ttyUSB0"})
    result = await radio_flow(hass)
    assert result["reason"] == "app_in_use"
    supervisor["manager"].async_set_addon_options.assert_not_called()


async def test_install_the_app(hass: HomeAssistant, aioclient_mock, supervisor) -> None:
    app(aioclient_mock)
    MockConfigEntry(domain="zha", title="Zigbee", data={"device": {"path": "/dev/ttyUSB0"}}).add_to_hass(hass)
    manager = supervisor["manager"]
    manager.async_get_addon_info.side_effect = [info(), info(), info(AddonState.NOT_RUNNING, {"firewall": False}),
                                                info(AddonState.RUNNING)]
    result = await radio_flow(hass)
    assert result["step_id"] == "port"
    options = result["data_schema"].schema["device"].config["options"]
    assert options[0]["value"] == BY_ID  # the Espressif board is listed first, nothing is preselected
    assert "used by Zigbee" in options[1]["label"]
    result = await hass.config_entries.flow.async_configure(result["flow_id"], {"device": "/dev/ttyUSB0"})
    assert result["errors"] == {"base": "port_in_use"}
    manager.async_schedule_install_addon.assert_not_called()

    result = await hass.config_entries.flow.async_configure(result["flow_id"], {"device": BY_ID})
    result = await finish(hass, result)
    assert result["type"] is FlowResultType.CREATE_ENTRY
    manager.async_schedule_install_addon.assert_awaited_once()
    manager.async_set_addon_options.assert_awaited_once_with(
        {"firewall": False, "device": BY_ID, "flow_control": False, "baudrate": "460800"})
    manager.async_schedule_start_addon.assert_awaited_once()


async def test_board_without_the_radio_firmware(hass: HomeAssistant, aioclient_mock, supervisor) -> None:
    app(aioclient_mock, version="OPENTHREAD/other")
    supervisor["manager"].async_get_addon_info.side_effect = [info(), info(), info(AddonState.NOT_RUNNING),
                                                              info(AddonState.RUNNING)]
    result = await radio_flow(hass)
    result = await hass.config_entries.flow.async_configure(result["flow_id"], {"device": BY_ID})
    result = await finish(hass, result)
    assert result["reason"] == "wrong_firmware"


async def test_without_apps_the_address_is_asked(hass: HomeAssistant, aioclient_mock) -> None:
    app(aioclient_mock)
    with patch("custom_components.esp_thread_router.config_flow.is_hassio", return_value=False), \
         patch("custom_components.esp_thread_router.async_setup_entry", return_value=True):
        result = await radio_flow(hass)
        assert result["step_id"] == "address"
        result = await hass.config_entries.flow.async_configure(result["flow_id"], {"url": URL.removeprefix("http://")})
    assert result["type"] is FlowResultType.CREATE_ENTRY
    assert result["data"] == {"mode": "usb", "url": URL}


# The sidebar

async def ask(client, number: int, path: str, method: str = "GET"):
    await client.send_json({"id": number, "type": f"{DOMAIN}/usb", "path": path, "method": method})
    return await client.receive_json()


async def test_sidebar_data(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker, hass_ws_client) -> None:
    app(aioclient_mock)
    await set_up(hass)
    client = await hass_ws_client(hass)
    answers = {}
    for number, path in enumerate(["info", "session", "status", "devices", "topology", "history",
                                   "events", "thread"], 1):
        answer = await ask(client, number, path)
        assert answer["success"], path
        answers[path] = answer["result"]
    assert answers["info"]["mode"] == "usb"
    assert answers["topology"]["routers"]
    assert answers["status"]["values"]["health"] == "Good"
    assert NETWORK_KEY not in str(answers)
    assert (await ask(client, 20, "topology", "POST"))["success"]
    # There is no way to ask for anything else.
    assert not (await ask(client, 21, "thread/dataset"))["success"]


async def test_sidebar_data_is_for_administrators(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker,
                                                  hass_ws_client, hass_read_only_access_token) -> None:
    app(aioclient_mock)
    await set_up(hass)
    client = await hass_ws_client(hass, hass_read_only_access_token)
    answer = await ask(client, 1, "status")
    assert answer["error"]["code"] == "unauthorized"


async def test_sidebar_says_when_the_app_is_gone(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker,
                                                 hass_ws_client) -> None:
    app(aioclient_mock)
    entry = await set_up(hass)
    aioclient_mock.clear_requests()
    aioclient_mock.get(f"{URL}/node", exc=TimeoutError)
    await entry.runtime_data.async_refresh()
    client = await hass_ws_client(hass)
    answer = await ask(client, 1, "status")
    assert "does not answer" in answer["error"]["message"]
    assert (await ask(client, 2, "history"))["success"]  # what was kept stays visible


async def test_sidebar_says_when_the_app_is_too_old(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker,
                                                    hass_ws_client) -> None:
    app(aioclient_mock)
    entry = await set_up(hass)
    aioclient_mock.clear_requests()
    aioclient_mock.get(f"{URL}/node", json=fixture("node"))
    aioclient_mock.get(f"{URL}/node/coprocessor/version", json=OURS)
    aioclient_mock.get(f"{URL}/api/devices", status=404)
    aioclient_mock.post(f"{URL}/api/actions", status=404)
    await entry.runtime_data.async_refresh()
    client = await hass_ws_client(hass)
    assert "too old" in (await ask(client, 1, "status"))["error"]["message"]


async def test_sidebar_entry_comes_and_goes(hass: HomeAssistant, aioclient_mock: AiohttpClientMocker) -> None:
    app(aioclient_mock)
    hass.config.components.add("frontend")
    base = "custom_components.esp_thread_router.panel."
    with patch(base + "panel_custom.async_register_panel") as add, \
         patch(base + "frontend.async_remove_panel") as remove:
        entry = await set_up(hass)
        assert add.call_args.kwargs["require_admin"] is True
        assert add.call_args.kwargs["frontend_url_path"] == "esp-thread-radio"
        await hass.config_entries.async_unload(entry.entry_id)
        remove.assert_called_once()
