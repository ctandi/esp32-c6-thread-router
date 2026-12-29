#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Checks the local API of a router: real board or mock device.

  tools/api_test.py                        start the mock and test it
  tools/api_test.py --url http://ADDRESS   test a board; its password is taken
                                           from ~/.config/esp-thread-router/

On a board this changes settings and creates access tokens. Use a test board.
"""

import argparse
import hashlib
import hmac
import http.client
import ipaddress
import pathlib
import re
import secrets
import socket
import sys
import time
import urllib.parse

import yaml

import dev_secrets
import mock_device
from router_client import Router

ROOT = pathlib.Path(__file__).resolve().parent.parent
FIRMWARE_ROUTES = ["http_server/api.c", "http_server/api_system.c", "otbr_rest/otbr_rest.c"]
LEVELS = {"AUTH_PUBLIC": "public", "AUTH_ANY": "any", "AUTH_OWNER": "owner", "AUTH_OTBR": "otbr",
          "AUTH_SETUP_OR_OWNER": "setup"}

checks = 0
failures = []


def check(condition, text):
    global checks
    checks += 1
    if not condition:
        failures.append(text)
        print("FAILED:", text)


def firmware_routes():
    """The route tables as written in the firmware source."""
    routes = []
    for name in FIRMWARE_ROUTES:
        source = (ROOT / "firmware/components" / name).read_text(encoding="utf-8")
        for method, path, level in re.findall(r'\{HTTP_(\w+), "([^"]+)", (AUTH_\w+), \w+\}', source):
            routes.append((method, path, LEVELS[level]))
    return routes


def test_tables():
    firmware = set(firmware_routes())
    mock = {(m, p, level) for m, p, level, _ in mock_device.ROUTES}
    check(firmware, "route tables found in the firmware")
    check(firmware == mock, f"mock and firmware routes differ: {sorted(firmware ^ mock)}")
    documented = yaml.safe_load((ROOT / "docs/api.yaml").read_text(encoding="utf-8"))["paths"]
    described = {(method.upper(), path) for path, item in documented.items() for method in item
                 if method in ("get", "post", "put", "delete")}
    wanted = {(m, p.replace("*", "{name}")) for m, p, _ in firmware}
    check(wanted == described, f"docs/api.yaml differs from the firmware: {sorted(wanted ^ described)}")


def test_without_login(url, setup_mode):
    anonymous = Router(url)
    for method, path, level in firmware_routes():
        if level == "public" or (level == "setup" and setup_mode):
            continue
        path = path.replace("*", "otbr")
        body = {} if method != "GET" else None
        status = anonymous.request(method, path, body)[0]
        check(status == 401, f"{method} {path} without login gave {status}, expected 401")
    for headers, label in (({"Authorization": "Bearer " + "0" * 64}, "a made-up token"),
                           ({"Cookie": "session=" + "0" * 32}, "a made-up session")):
        status = anonymous.request("GET", "/router/v1/status", headers=headers)[0]
        check(status == 401, f"{label} gave {status}, expected 401")


def test_host_header(url):
    parts = urllib.parse.urlparse(url)
    connection = http.client.HTTPConnection(parts.hostname, parts.port or 80, timeout=10)
    connection.request("GET", "/router/v1/info", headers={"Host": "evil.example.com"})
    status = connection.getresponse().status
    connection.close()
    check(status == 421, f"a foreign Host name gave {status}, expected 421")


def test_deep_nesting(url):
    """A request made to overflow the parser must be refused, and the router must stay up."""
    anonymous = Router(url)
    body = b'{"password":' + b"[" * 2000 + b"]" * 2000 + b"}"
    status = anonymous.request("POST", "/router/v1/login", raw=body, headers={"Content-Type": "application/json"})[0]
    check(status == 400, f"deeply nested JSON gave {status}, expected 400")
    before = anonymous.api("GET", "info")[0]
    check(before == 200, "the router still answers after deeply nested JSON")


def test_proof(url, token):
    anonymous = Router(url)
    nonce = secrets.token_bytes(16)
    status, body, _ = anonymous.api("POST", "prove", {"nonce": nonce.hex()})
    address = ipaddress.ip_address(socket.gethostbyname(urllib.parse.urlparse(url).hostname)).packed
    key = hashlib.sha256(token.encode()).digest()
    expected = hmac.new(key, b"esp-thread-router identity v1" + nonce + address, hashlib.sha256).hexdigest()
    check(status == 200 and body.get("proof") == expected, f"the router proves it holds the token ({status})")
    check(anonymous.api("POST", "prove", {"nonce": "zz"})[0] == 400, "a bad nonce is refused")


def scan_result(owner):
    """Waits for the measurement. A real router can lose its Wi-Fi for a moment meanwhile."""
    body = {}
    for _ in range(30):
        time.sleep(1)
        try:
            body = owner.api("GET", "channels/scan")[1]
        except OSError:
            continue
        if body.get("state") != "running":
            break
    return body


def test_owner(url, password):
    owner = Router(url)
    owner.log_in(password)

    status, info, headers = owner.api("GET", "info")
    check(status == 200 and info["product"] == "esp-thread-router", "info")
    check(headers.get("Access-Control-Allow-Origin") is None, "no cross-origin access")
    check("default-src 'self'" in (headers.get("Content-Security-Policy") or ""), "content security policy")

    status = owner.api("POST", "restart", headers={"X-CSRF-Token": "0" * 32})[0]
    check(status == 403, f"a wrong CSRF value gave {status}, expected 403")

    entities = yaml.safe_load((ROOT / "shared/entities.yaml").read_text(encoding="utf-8"))
    keys = {e["key"] for e in entities if "wifi" in e.get("modes", ["wifi"])}  # not the USB-only ones
    status, body, _ = owner.api("GET", "status")
    check(status == 200 and set(body["values"]) == keys, f"status carries every entity ({status})")
    for name, member in (("history", "hours"), ("devices", "neighbors"), ("events", "events"),
                         ("topology", "routers"), ("thread", "has_network"), ("radio", "test"),
                         ("update", "current"), ("settings", "radio_mode"), ("tokens", "otbr")):
        status, body, _ = owner.api("GET", name)
        check(status == 200 and member in body, f"GET {name} ({status})")

    # Twice: a measurement that never finishes makes every later one fail.
    for attempt in (1, 2):
        status = owner.api("POST", "channels/scan", {})[0]
        check(status == 202, f"starting channel scan {attempt} ({status})")
        body = scan_result(owner)
        check(body.get("state") == "done" and len(body.get("channels", [])) == 16, f"channel scan {attempt}: {body.get('state')}")
    status = owner.api("POST", "radio/test", {"rloc16": 0xfffe})[0]
    check(status == 409, f"a radio test for a missing device gave {status}, expected 409")

    before = owner.api("GET", "settings")[1]
    status = owner.api("POST", "settings", {"mqtt_user": "tester", "mqtt_password": "not-a-real-one"})[0]
    after = owner.api("GET", "settings")[1]
    check(status == 200 and after["mqtt_user"] == "tester" and after["mqtt_password_set"], "settings are saved")
    check("mqtt_password" not in after and "wifi_password" not in after, "passwords are never sent back")
    for bad in ({"radio_mode": "turbo"}, {"cca_threshold": 0}, {"mqtt_url": "mqtt://a:b@host"}, {"name": ""},
                {"update_check": "yes"}, {"board": "no_such_board"}, {"board": 1}):
        status = owner.api("POST", "settings", bad)[0]
        check(status == 400, f"setting {bad} gave {status}, expected 400")
    owner.api("POST", "settings", {"mqtt_user": before["mqtt_user"], "mqtt_password": ""})

    status = owner.api("POST", "update/upload", raw=b"not firmware" * 100,
                       headers={"Content-Type": "application/octet-stream"})[0]
    check(status == 400, f"a junk firmware file gave {status}, expected 400")
    status = owner.api("POST", "setup", {"password": "another-password"})[0]
    check(status == 409, f"setting a second first password gave {status}, expected 409")
    return owner


def test_tokens(url, owner):
    anonymous = Router(url)
    integration = owner.api("POST", "tokens", {"name": "integration"})[1]["token"]
    created = owner.api("POST", "tokens", {"name": "otbr"})[1]
    otbr = created["token"]
    check(created["url"].startswith("http://ha:") and otbr in created["url"], "address for Home Assistant")

    test_proof(url, integration)
    bearer = {"Authorization": "Bearer " + integration}
    check(anonymous.api("GET", "status", headers=bearer)[0] == 200, "integration token reads the status")
    for name in ("settings", "tokens", "session"):
        status = anonymous.api("GET", name, headers=bearer)[0]
        check(status == 401, f"integration token must not open {name} ({status})")
    check(anonymous.request("GET", "/node/dataset/active", headers=bearer)[0] == 401,
          "integration token must not read the network key")

    bearer = {"Authorization": "Bearer " + otbr}
    check(anonymous.request("GET", "/api/actions", headers=bearer)[0] == 200, "OTBR token works")
    check(anonymous.api("GET", "status", headers=bearer)[0] == 401, "OTBR token only opens its own addresses")

    # No secret may appear in the file people attach to bug reports.
    status, body, _ = owner.api("GET", "diagnostics")
    text = str(body)
    check(status == 200 and "values" in body, "diagnostic file")
    secrets_to_find = [integration, otbr, owner.csrf]
    status, dataset, _ = owner.api("POST", "thread/dataset", {})
    if status == 200:
        secrets_to_find.append(dataset["dataset"])
        tlvs, i = bytes.fromhex(dataset["dataset"]), 0
        while i + 2 <= len(tlvs):
            if tlvs[i] in (4, 5):  # PSKc and network key
                secrets_to_find.append(tlvs[i + 2 : i + 2 + tlvs[i + 1]].hex())
            i += 2 + tlvs[i + 1]
    ssid = owner.api("GET", "settings")[1]["wifi_ssid"]
    if len(ssid) > 3:
        secrets_to_find.append(ssid)
    for secret in secrets_to_find:
        check(secret.lower() not in text.lower(), "the diagnostic file contains a secret")

    for name in ("integration", "otbr"):
        check(owner.api("DELETE", "tokens/" + name)[0] == 200, f"revoke {name}")
    check(anonymous.api("GET", "status", headers={"Authorization": "Bearer " + integration})[0] == 401,
          "a revoked token no longer works")
    check(anonymous.api("POST", "prove", {"nonce": "0" * 32})[0] == 404, "no proof without a token")


def test_guessing(url, password):
    anonymous = Router(url)
    codes = [anonymous.api("POST", "login", {"password": "wrong-password"})[0] for _ in range(7)]
    check(429 in codes and 200 not in codes, f"guessing is slowed down ({codes})")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--url")
    args = parser.parse_args()
    server = None
    if args.url:
        url, password = args.url, dev_secrets.get("router_password")
    else:
        password = "test-password"
        server, _ = mock_device.serve(port=0)
        url = f"http://127.0.0.1:{server.server_address[1]}"

    test_tables()
    setup_mode = Router(url).api("GET", "info")[1]["wifi_setup"]
    test_without_login(url, setup_mode)
    test_deep_nesting(url)
    if not server:
        test_host_header(url)  # the mock does not check the name
    owner = test_owner(url, password)
    test_tokens(url, owner)
    test_guessing(url, password)

    if server:
        server.shutdown()
    print(f"{checks - len(failures)} of {checks} checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
