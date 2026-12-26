#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Sets up the integration in the test Home Assistant against the pretend router.

  tools/ha_dev.py up      # once
  tools/ha_integration_test.py

Discovery over the network cannot be tested here (Docker does not pass mDNS on);
the unit tests in tests/ cover that step.
"""

import json
import sys
import time

import dev_secrets
import ha_dev
import mock_device

HOST, PORT = "172.17.0.1", 8765  # this PC as seen from the container
DOMAIN = "esp_thread_router"
failures = []


def check(name, condition, detail=""):
    print(("PASS " if condition else "FAIL ") + name + (f"  ({detail})" if detail and not condition else ""))
    if not condition:
        failures.append(name)


def api(method, path, body=None):
    return ha_dev.request(method, path, body, token=ha_dev.token())


def states():
    """Entity states of the integration, keyed by entity id."""
    template = "{{ integration_entities('" + DOMAIN + "') | list | to_json }}"
    ids = api("POST", "/api/template", {"template": template})[1]
    ids = ids if isinstance(ids, list) else json.loads(ids)
    everything = {s["entity_id"]: s for s in api("GET", "/api/states")[1]}
    return {i: everything.get(i) for i in ids}


def wait_for(condition, seconds=60):
    end = time.time() + seconds
    while time.time() < end:
        if condition():
            return True
        time.sleep(3)
    return False


def entries():
    status, result = api("GET", f"/api/config/config_entries/entry?domain={DOMAIN}")
    return result if status == 200 else []


def reauth_flows():
    flows = ha_dev.websocket({"type": "config_entries/flow/progress"}) or []
    return [f for f in flows if f.get("handler") == DOMAIN]


def main():
    password = dev_secrets.get("router_password")
    server, router = mock_device.serve(host=HOST, port=PORT, password=password, scenario="fair")
    for entry in entries():
        api("DELETE", f"/api/config/config_entries/entry/{entry['entry_id']}")

    result = ha_dev.config_flow(DOMAIN, {"host": HOST, "port": PORT}, {"password": "not-the-password"})
    check("a wrong password is refused", result.get("errors") == {"base": "invalid_auth"}, result)
    result = api("POST", f"/api/config/config_entries/flow/{result['flow_id']}", {"password": password})[1]
    check("setup with the right password works", result.get("type") == "create_entry", result)
    check("the router created an integration token", "integration" in router.tokens)
    check("the login session was closed again", not router.sessions, router.sessions)

    result = ha_dev.config_flow(DOMAIN, {"host": HOST, "port": PORT})
    check("the same router cannot be added twice", result.get("reason") == "already_configured", result)

    found = states()
    check("one sensor per value plus the update entity", len(found) == len(mock_device.ENTITIES) + 1, len(found))
    by_name = {s["attributes"].get("friendly_name"): s for s in found.values() if s}
    health = by_name.get("Thread Router Health", {})
    check("health shows the router's rating", health.get("state") == "Fair", health)
    lost = by_name.get("Thread Router Lost Thread messages", {})
    check("losses are a percentage", lost.get("state") == "2.1" and lost["attributes"]["unit_of_measurement"] == "%", lost)
    update = next((s for i, s in found.items() if i.startswith("update.")), None)
    check("an update is offered", bool(update) and update["state"] == "on"
          and update["attributes"]["latest_version"] == "0.1.0", update)

    if update:
        status = api("POST", "/api/services/update/install", {"entity_id": update["entity_id"]})[0]
        check("the update button reaches the router", status == 200 and router.update["state"] != "idle",
              (status, router.update["state"]))

    entry = entries()[0]
    status, download = api("GET", f"/api/diagnostics/config_entry/{entry['entry_id']}")
    text = json.dumps(download)
    check("the diagnostics file downloads", status == 200 and "values" in text, status)
    check("it contains no token, address or network name",
          all(secret not in text for secret in (router.tokens["integration"], HOST, "MockNetwork", password)))

    # A revoked token, for example after a factory reset.
    router.tokens.clear()
    check("Home Assistant asks for the password again", wait_for(lambda: reauth_flows()))
    flows = reauth_flows()
    if flows:
        result = api("POST", f"/api/config/config_entries/flow/{flows[0]['flow_id']}", {"password": password})[1]
        check("logging in again works", result.get("reason") == "reauth_successful", result)
        check("values come back", wait_for(lambda: any(
            s and s["attributes"].get("friendly_name") == "Thread Router Health" and s["state"] == "Fair"
            for s in states().values())))

    server.shutdown()
    server.server_close()
    check("values show as unavailable while the router is off", wait_for(lambda: all(
        s["state"] == "unavailable" for s in states().values() if s)))
    api("DELETE", f"/api/config/config_entries/entry/{entry['entry_id']}")
    check("removing the router removes its entities", not states())

    print(f"\n{len(failures)} failed" if failures else "\nAll integration checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
