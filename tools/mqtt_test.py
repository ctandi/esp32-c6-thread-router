#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Checks MQTT with a real router and the test Home Assistant (docs/PLAN.md, M7).

  tools/ha_dev.py up
  tools/mqtt_test.py

Needs a router set up by tools/board_test.py. Restarts the test broker and Home Assistant.
"""

import socket
import sys
import time

import dev_secrets
import ha_dev
from router_client import Router

BROKER_FOR_HA = "172.17.0.1"  # this PC as seen from the Home Assistant container
failures = []


def check(name, condition, detail=""):
    print(("PASS " if condition else "FAIL ") + name + (f"  ({detail})" if detail else ""), flush=True)
    if not condition:
        failures.append(name)


def wait_for(function, seconds=120):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            value = function()
            if value:
                return value
        except (OSError, ValueError, KeyError, TypeError, RuntimeError):
            pass
        time.sleep(5)
    return None


def api(method, path, body=None):
    return ha_dev.request(method, path, body, token=ha_dev.token())


def states():
    """States of the router's MQTT entities, keyed by name."""
    template = "{{ integration_entities('mqtt') | list | to_json }}"
    ids = api("POST", "/api/template", {"template": template})[1]
    everything = {s["entity_id"]: s for s in api("GET", "/api/states")[1]}
    return {everything[i]["attributes"].get("friendly_name", i): dict(everything[i], domain=i.split(".")[0])
            for i in ids if i in everything}


def alive():
    """The entities, once health has a real value."""
    found = states()
    health = next((s for name, s in found.items() if name.endswith(" Health")), None)
    return found if health and health["state"] in ("Good", "Fair", "Poor") else None


def main():
    url = dev_secrets.load()["board_url"]
    router = Router(url)
    router.log_in(dev_secrets.get("router_password"))
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.connect((url.split("//")[1].split(":")[0], 80))
        this_pc = probe.getsockname()[0]

    entries = api("GET", "/api/config/config_entries/entry?domain=mqtt")[1]
    if not entries:
        result = ha_dev.config_flow("mqtt", {"broker": BROKER_FOR_HA, "port": 1883, "protocol": "5",
                                             "other_settings": {"set_client_cert": False, "set_ca_cert": "off",
                                                                "transport": "tcp"},
                                             "username": ha_dev.MQTT_USER,
                                             "password": dev_secrets.get("mqtt_password")})
        check("Home Assistant connects to the broker", isinstance(result, dict)
              and result.get("type") == "create_entry", str(result)[:200])
    router.api("DELETE", "tokens/integration")  # otherwise the router stays quiet on MQTT

    code = router.api("POST", "settings", {
        "mqtt_enabled": True, "mqtt_url": f"mqtt://{this_pc}:1883", "mqtt_user": ha_dev.MQTT_USER,
        "mqtt_password": dev_secrets.get("mqtt_password")})[0]
    check("the router takes the broker settings", code == 200, str(code))
    check("the router connects", bool(wait_for(lambda: router.api("GET", "status")[1]["mqtt_connected"], 60)))
    found = wait_for(alive)
    check("entities appear in Home Assistant", bool(found), f"{len(found or {})} entities")
    if not found:
        return 1
    count = len(found)
    check("including the firmware update", any(s["domain"] == "update" for s in found.values()))

    ha_dev.docker("stop", "etr-mqtt")
    check("values are unavailable without the broker", bool(wait_for(
        lambda: all(s["state"] == "unavailable" for s in states().values()), 60)))
    ha_dev.docker("start", "etr-mqtt")
    check("they come back after the broker restarts", bool(wait_for(alive, 180)))

    ha_dev.docker("restart", "etr-ha")
    check("they come back after Home Assistant restarts", bool(wait_for(alive, 300)))
    check("with the same number of entities", len(states()) == count)

    router.api("POST", "tokens", {"name": "integration"})
    check("the MQTT entities go away once the integration has access",
          bool(wait_for(lambda: not states(), 90)))
    router.api("DELETE", "tokens/integration")
    check("and return when its access is removed", bool(wait_for(alive, 120)))
    data = dev_secrets.load()
    data["board_token"] = router.api("POST", "tokens", {"name": "integration"})[1]["token"]
    dev_secrets.save(data)
    router.api("POST", "settings", {"mqtt_enabled": False, "mqtt_url": ""})

    print(f"{len(failures)} failed" if failures else "All passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
