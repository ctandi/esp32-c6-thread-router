#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A throw-away Home Assistant and MQTT broker in Docker, for tests only.

  tools/ha_dev.py up      # start both and set up Home Assistant
  tools/ha_dev.py down    # remove both and their data

Home Assistant is reachable at http://127.0.0.1:8123 on this PC only.
The MQTT broker listens on port 1883 and requires a password.
"""

import json
import os
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request

import dev_secrets

HA = "http://127.0.0.1:8123"
CLIENT_ID = HA + "/"
HA_IMAGE = "ghcr.io/home-assistant/home-assistant:stable"
MQTT_IMAGE = "eclipse-mosquitto:2"
MQTT_USER = "router"
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def docker(*args, check=True, **kwargs):
    return subprocess.run(["docker", *args], check=check, capture_output=True, text=True, **kwargs)


def request(method, path, body=None, token=None, form=False, timeout=90):
    headers, data = {}, None
    if form:
        data = urllib.parse.urlencode(body).encode()
        headers["Content-Type"] = "application/x-www-form-urlencoded"
    elif body is not None:
        data = json.dumps(body).encode()
        headers["Content-Type"] = "application/json"
    if token:
        headers["Authorization"] = "Bearer " + token
    req = urllib.request.Request(HA + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as response:
            text = response.read().decode()
            return response.status, json.loads(text) if text.startswith(("{", "[")) else text
    except urllib.error.HTTPError as error:
        return error.code, error.read().decode()


def token():
    """A fresh access token for the test Home Assistant."""
    status, result = request(
        "POST",
        "/auth/token",
        {"grant_type": "refresh_token", "refresh_token": dev_secrets.load()["ha_refresh_token"],
         "client_id": CLIENT_ID},
        form=True,
    )
    if status != 200:
        raise RuntimeError(f"no token: {status}")
    return result["access_token"]


def start_mqtt():
    password = dev_secrets.get("mqtt_password")
    docker("rm", "-f", "etr-mqtt", check=False)
    docker("volume", "create", "etr-mqtt")
    config = "listener 1883\nallow_anonymous false\npassword_file /mosquitto/config/passwords\n"
    # The password goes in over stdin so it does not show up in the process list.
    docker(
        "run", "--rm", "-i", "-v", "etr-mqtt:/mosquitto/config", MQTT_IMAGE, "sh", "-c",
        "printf '%s' \"$0\" > /mosquitto/config/mosquitto.conf; read -r p; "
        "touch /mosquitto/config/passwords; mosquitto_passwd -b /mosquitto/config/passwords router \"$p\"; "
        "chown -R mosquitto:mosquitto /mosquitto/config; chmod 600 /mosquitto/config/passwords",
        config, input=password + "\n",
    )
    docker("run", "-d", "--name", "etr-mqtt", "-p", "1883:1883", "-v", "etr-mqtt:/mosquitto/config", MQTT_IMAGE)


def start_ha():
    docker("rm", "-f", "etr-ha", check=False)
    docker("volume", "create", "etr-ha")
    docker(
        "run", "-d", "--name", "etr-ha", "-p", "127.0.0.1:8123:8123",
        "--add-host", "host.docker.internal:host-gateway",
        "-v", "etr-ha:/config",
        "-v", f"{REPO}/custom_components:/config/custom_components:ro",
        HA_IMAGE,
    )
    for _ in range(120):
        try:
            if request("GET", "/api/onboarding", timeout=5)[0] == 200:
                return
        except (OSError, urllib.error.URLError):
            pass
        time.sleep(2)
    raise RuntimeError("Home Assistant did not start")


def onboard():
    password = dev_secrets.get("ha_password")
    status, result = request(
        "POST", "/api/onboarding/users",
        {"client_id": CLIENT_ID, "name": "Test", "username": "test", "password": password, "language": "en"},
    )
    if status != 200:
        raise RuntimeError(f"onboarding failed: {status}")
    status, tokens = request(
        "POST", "/auth/token",
        {"grant_type": "authorization_code", "code": result["auth_code"], "client_id": CLIENT_ID}, form=True,
    )
    data = dev_secrets.load()
    data["ha_refresh_token"] = tokens["refresh_token"]
    dev_secrets.save(data)
    access = tokens["access_token"]
    for step, body in (("core_config", {}), ("analytics", {}),
                       ("integration", {"client_id": CLIENT_ID, "redirect_uri": CLIENT_ID})):
        request("POST", f"/api/onboarding/{step}", body, token=access)


def config_flow(handler, *steps):
    """Runs a setup dialog. Returns the last answer."""
    access = token()
    status, result = request("POST", "/api/config/config_entries/flow", {"handler": handler}, token=access)
    for data in steps:
        if status != 200 or result.get("type") not in ("form", "menu"):
            break
        status, result = request("POST", f"/api/config/config_entries/flow/{result['flow_id']}", data, token=access)
    return result


# Some things Home Assistant only answers over WebSocket. The image has aiohttp, so this runs inside it.
WEBSOCKET = """
import aiohttp, asyncio, json, sys
async def main():
    token, message = json.loads(sys.stdin.read())
    async with aiohttp.ClientSession() as session, session.ws_connect("http://127.0.0.1:8123/api/websocket") as ws:
        await ws.receive_json()
        await ws.send_json({"type": "auth", "access_token": token})
        await ws.receive_json()
        await ws.send_json(dict(message, id=1))
        print(json.dumps(await ws.receive_json()))
asyncio.run(main())
"""


def websocket(message):
    """Sends one message and returns the result."""
    # Token and message go in over stdin so they do not show up in the process list.
    answer = docker("exec", "-i", "etr-ha", "python3", "-c", WEBSOCKET, input=json.dumps([token(), message])).stdout
    return json.loads(answer).get("result")


def main():
    action = sys.argv[1] if len(sys.argv) > 1 else ""
    if action == "up":
        os.makedirs(f"{REPO}/custom_components", exist_ok=True)
        start_mqtt()
        start_ha()
        onboard()
        print("Home Assistant and the MQTT broker are running")
    elif action == "down":
        docker("rm", "-f", "etr-ha", "etr-mqtt", check=False)
        docker("volume", "rm", "etr-ha", "etr-mqtt", check=False)
        print("Removed")
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
