#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""A pretend router on this PC, with sample data.

It serves the web interface from web/ and answers the same addresses as the
firmware, so the interface, the Home Assistant integration and the tests can be
developed without hardware. It is not the firmware: behaviour on a real board
has to be checked on a board (tools/api_test.py works against both).

  tools/mock_device.py [--port 8080] [--host 127.0.0.1] [--password PASSWORD]
                       [--scenario fair|good|new|wifi]
"""

import argparse
import base64
import copy
import hashlib
import hmac
import ipaddress
import json
import pathlib
import secrets
import sys
import threading
import time
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import yaml

ROOT = pathlib.Path(__file__).resolve().parent.parent
ENTITIES = yaml.safe_load((ROOT / "shared/entities.yaml").read_text(encoding="utf-8"))
BOARD_IDS = tuple(b["id"] for b in yaml.safe_load((ROOT / "shared/boards.yaml").read_text(encoding="utf-8"))["boards"])
TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
         ".js": "text/javascript; charset=utf-8", ".svg": "image/svg+xml"}
VERSION = "0.1.0-beta.3"
# An example dataset made of zeros and counting bytes, not a real network.
SAMPLE_TLVS = (
    "0e080000000000010000"                  # active timestamp
    "000300000f"                            # channel
    "35060004001fffe0"                      # channel mask
    "02080011223344556677"                  # extended PAN ID
    "0708fd00112233440000"                  # mesh-local prefix
    "051000112233445566778899aabbccddeeff"  # network key (an example, not a real one)
    "030b4d6f636b4e6574776f726b"            # network name
    "01021234"                              # PAN ID
    "0410000102030405060708090a0b0c0d0e0f"  # PSKc (example)
    "0c0402a0f7f8"                          # security policy
)


class Router:
    def __init__(self, password=None, scenario="fair"):
        self.lock = threading.Lock()
        self.scenario = scenario
        self.password = password
        self.sessions = {}  # id -> csrf
        self.failures = 0
        self.locked_until = 0.0
        self.tokens = {}    # name -> token
        self.started = time.monotonic()
        self.name = "Thread Router"
        self.has_network = scenario != "new"
        self.enabled = self.has_network
        self.active = SAMPLE_TLVS if self.has_network else None
        self.pending = None
        self.channel = 20
        self.settings = {
            "name": self.name, "board": "xiao_esp32c6", "external_antenna": True, "radio_mode": "auto",
            "channel_auto": False, "cca_threshold": -75, "mqtt_enabled": False, "mqtt_url": "", "mqtt_user": "",
            "mqtt_password_set": False, "mqtt_ca_set": False, "mqtt_force_discovery": False, "update_check": True,
            "update_auto": False, "update_beta": True, "update_url": "", "extra_host": "", "wifi_ssid": "Home",
        }
        self.update = {"state": "idle", "progress": 0, "current": VERSION, "checked": True, "available": False,
                       "testing": False, "latest": VERSION, "notes": "", "error": ""}
        if scenario == "fair":
            self.update.update(available=True, latest="0.1.0", notes="Sample release notes.")
        self.test = {"running": False, "finished": False, "aborted": False, "rloc16": 0, "elapsed_s": 0,
                     "total_s": 1200, "balanced": {"sent": 0, "received": 0, "avg_ms": 0},
                     "prefer_thread": {"sent": 0, "received": 0, "avg_ms": 0}}
        self.events = [(300, "Radio: Wi-Fi interrupted more than 5 % of the Thread transmissions."),
                       (20, "Thread role is now leader"), (8, "Border router started"),
                       (1, f"Started {VERSION} (power on)")]

    # ---------- data ----------

    def uptime(self):
        return int(time.monotonic() - self.started) + 93784

    def values(self):
        fair = self.scenario == "fair"
        on = self.has_network and self.enabled
        health = "Poor" if not on else "Fair" if fair else "Good"
        reason = ("No Thread network is set up yet." if not self.has_network else
                  "Thread is switched off." if not on else
                  "Some Thread messages are getting lost." if fair else "No problems seen.")
        values = {
            "health": health, "health_reason": reason, "lost_messages": 2.1 if fair else 0.3,
            "interrupted_by_wifi": 6.4 if fair else 0.8, "channel_busy": 3.2, "retries": 9.5 if fair else 2.0,
            "damaged_frames": 0.4, "thread_role": "leader" if on else "disabled",
            "thread_channel": self.channel if self.has_network else None,
            "thread_network_name": "MockNetwork" if self.has_network else "", "thread_devices": 3 if on else 0,
            "thread_neighbors": 3 if on else 0, "thread_children": 2 if on else 0, "thread_routers": 2 if on else 0,
            "other_border_routers": 0, "thread_rx_packets": 18234, "thread_tx_packets": 12011,
            "routed_in_packets": 9120, "routed_out_packets": 14456, "wifi_signal": -58, "wifi_channel": 6,
            "wifi_reconnects": 1, "uptime": self.uptime(), "free_memory": 148320, "lowest_free_memory": 121004,
            "temperature": 44.2, "restart_reason": "power on",
            "radio_mode": {"balanced": "Balanced", "prefer_thread": "Prefer Thread", "auto": "Automatic"}[
                self.settings["radio_mode"]],
            "radio_priority": "Prefer Thread" if fair else "Balanced",
        }
        missing = {e["key"] for e in ENTITIES if "wifi" in e.get("modes", ["wifi"])} ^ set(values)
        if missing:
            raise RuntimeError(f"mock values differ from shared/entities.yaml: {missing}")
        return values

    def devices(self):
        if not (self.has_network and self.enabled):
            return {"neighbors": [], "hosts": []}

        def device(address, rloc, name, role, mains, rssi, quality, error, age):
            return {"address": address, "rloc16": rloc, "name": name, "role": role, "mains_powered": mains,
                    "rssi": rssi, "rssi_last": rssi, "link_quality": quality, "age_s": age, "frame_error": error,
                    "message_error": 0.0}

        return {
            "neighbors": [
                device("1a2b3c4d5e6f0001", 0x4400, "kitchen-plug", "router", True, -61, 3, 0.4, 2),
                device("1a2b3c4d5e6f0002", 0x0401, "hallway-button", "child", False, -78, 2, 1.9, 240),
                device("1a2b3c4d5e6f0003", 0x0402, "cellar-sensor", "child", False, -91, 1, 8.7, 660),
            ],
            "hosts": [{"name": n, "ip": f"fd00:1234::{i}"} for i, n in
                      enumerate(["kitchen-plug", "hallway-button", "cellar-sensor"], 1)],
        }

    def topology(self):
        return {"running": False, "complete": True, "routers": [
            {"address": "aabbccddeeff0011", "rloc16": 0x0400, "router_id": 1, "self": True, "leader": True,
             "border_router": True, "links": [{"router_id": 17, "quality": 3}],
             "children": [{"rloc16": 0x0401, "link_quality": 2, "mains_powered": False},
                          {"rloc16": 0x0402, "link_quality": 1, "mains_powered": False}]},
            {"address": "1a2b3c4d5e6f0001", "rloc16": 0x4400, "router_id": 17, "self": False, "leader": False,
             "border_router": False, "links": [{"router_id": 1, "quality": 3}], "children": []},
        ]}

    def history(self):
        lost = [0.7, 0.6, 0.5, 0.5, 0.4, 0.5, 0.8, 1.1, 0.9, 0.7, 0.8, 1.0, 0.9, 0.7, 1.0, 1.3, 1.7, 2.1, 3.4, 4.8,
                6.0, 4.3, 2.5, 2.1]
        if self.scenario != "fair":
            lost = [x / 8 for x in lost]
        return {"interval_s": 3600, "hours": [
            {"attempts": 900, "lost": round(x, 2), "interrupted": round(x * 2, 2), "busy": 3.0, "retries": x * 3}
            for x in (lost if self.has_network else [])]}

    def status(self):
        return {"name": self.settings["name"], "version": VERSION, "update_available": self.update["available"],
                "latest_version": self.update["latest"] if self.update["available"] else VERSION,
                "update_running": self.update["state"] in ("downloading", "restarting"),
                "update_progress": self.update["progress"], "mqtt_enabled": self.settings["mqtt_enabled"],
                "mqtt_connected": self.settings["mqtt_enabled"], "radio_test_running": self.test["running"],
                "has_network": self.has_network, "ip": "192.0.2.10", "values": self.values()}

    def thread(self):
        return {"available": True, "has_network": self.has_network, "enabled": self.enabled,
                "role": "leader" if self.has_network and self.enabled else "disabled",
                "network_name": "MockNetwork" if self.has_network else "", "channel": self.channel,
                "pan_id": 0x1234, "ext_pan_id": "0011223344556677", "address": "aabbccddeeff0011",
                "pending_change": self.pending is not None}


def parse_tlvs(text):
    data = bytes.fromhex(text)
    result = {}
    i = 0
    while i + 2 <= len(data):
        kind, length = data[i], data[i + 1]
        if i + 2 + length > len(data):
            raise ValueError("broken TLVs")
        result[kind] = data[i + 2 : i + 2 + length]
        i += 2 + length
    if i != len(data) or not result:
        raise ValueError("broken TLVs")
    return result


def dataset_json(text):
    tlvs = parse_tlvs(text)
    out = {}
    if 14 in tlvs:
        stamp = int.from_bytes(tlvs[14], "big")
        out["activeTimestamp"] = {"seconds": stamp >> 16, "ticks": (stamp >> 1) & 0x7FFF,
                                  "authoritative": bool(stamp & 1)}
    if 0 in tlvs:
        out["channel"] = int.from_bytes(tlvs[0][1:], "big")
    if 2 in tlvs:
        out["extPanId"] = tlvs[2].hex()
    if 3 in tlvs:
        out["networkName"] = tlvs[3].decode(errors="replace")
    if 5 in tlvs:
        out["networkKey"] = tlvs[5].hex()
    if 1 in tlvs:
        out["panId"] = int.from_bytes(tlvs[1], "big")
    if 4 in tlvs:
        out["pskc"] = tlvs[4].hex()
    return out


def build_tlvs(fields, base):
    tlvs = parse_tlvs(base or SAMPLE_TLVS)
    if "channel" in fields:
        tlvs[0] = b"\x00" + int(fields["channel"]).to_bytes(2, "big")
    if "networkName" in fields:
        tlvs[3] = fields["networkName"].encode()
    for key, kind in (("networkKey", 5), ("extPanId", 2), ("pskc", 4)):
        if key in fields:
            tlvs[kind] = bytes.fromhex(fields[key])
    if "panId" in fields:
        tlvs[1] = int(fields["panId"]).to_bytes(2, "big")
    return b"".join(bytes([k, len(v)]) + v for k, v in tlvs.items()).hex()


def nesting(value):
    if isinstance(value, dict):
        value = list(value.values())
    return 1 + max(map(nesting, value), default=0) if isinstance(value, list) else 0


def setting_ok(key, value):
    """The same limits as the firmware applies."""
    if key == "name":
        return isinstance(value, str) and 0 < len(value) <= 32
    if key == "board":
        return value in BOARD_IDS
    if key == "radio_mode":
        return value in ("balanced", "prefer_thread", "auto")
    if key == "cca_threshold":
        return type(value) is int and -95 <= value <= -55
    if key in ("mqtt_url", "update_url"):
        schemes = ("mqtt://", "mqtts://") if key == "mqtt_url" else ("https://", "http://")
        return isinstance(value, str) and (value == "" or (value.startswith(schemes) and "@" not in value))
    return True


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    router: Router

    def log_message(self, *args):
        pass

    # ---------- answering ----------

    def reply(self, status, body=None, content_type="application/json", headers=None):
        if body is None:
            data = b""
        elif isinstance(body, bytes):
            data = body
        elif content_type == "application/json":
            data = json.dumps(body).encode()
        else:
            data = body.encode()
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Content-Security-Policy", "default-src 'self'; frame-ancestors 'none'; base-uri 'none'")
        self.send_header("Cache-Control", "no-store")
        for key, value in (headers or {}).items():
            self.send_header(key, value)
        self.end_headers()
        if status != HTTPStatus.NO_CONTENT:
            self.wfile.write(data)

    def error(self, status, message):
        self.reply(status, {"error": message})

    def json_body(self):
        if not self.headers.get("Content-Type", "").startswith("application/json"):
            self.error(415, "Send the request as application/json.")
            return None
        try:
            data = json.loads(self.body)
            if not isinstance(data, dict) or nesting(data) > 16:  # the firmware's limit
                raise ValueError
        except (ValueError, RecursionError):
            self.error(400, "The request is not valid JSON.")
            return None
        return data

    # ---------- login ----------

    def session_id(self):
        for part in self.headers.get("Cookie", "").split(";"):
            key, _, value = part.strip().partition("=")
            if key == "session" and value in self.router.sessions:
                return value
        return None

    def bearer(self):
        kind, _, value = self.headers.get("Authorization", "").partition(" ")
        if kind.lower() == "bearer":
            return value
        if kind.lower() == "basic":
            try:
                return base64.b64decode(value).decode().partition(":")[2]
            except ValueError:
                return None
        return None

    def authorised(self, level):
        if level == "public" or (level == "setup" and self.router.scenario == "wifi"):
            return True
        session = self.session_id()
        if session:
            if self.command != "GET" and self.headers.get("X-CSRF-Token") != self.router.sessions[session]:
                self.error(403, "The page is out of date. Please reload it.")
                return False
            return True
        token = self.bearer()
        wanted = {"any": "integration", "otbr": "otbr"}.get(level)
        if token and wanted and self.router.tokens.get(wanted) == token:
            return True
        self.error(401, "Please log in.")
        return False

    def start_session(self):
        session, csrf = secrets.token_hex(16), secrets.token_hex(16)
        self.router.sessions[session] = csrf
        self.reply(200, {"csrf": csrf},
                   headers={"Set-Cookie": f"session={session}; HttpOnly; SameSite=Strict; Path=/"})

    # ---------- dispatch ----------

    def handle_request(self):
        length = int(self.headers.get("Content-Length") or 0)
        self.body = self.rfile.read(length) if length else b""
        path = self.path.split("?")[0]
        for method, pattern, level, name in ROUTES:
            match = path.startswith(pattern[:-1]) if pattern.endswith("*") else path == pattern
            if match and method == self.command:
                with self.router.lock:
                    if self.authorised(level):
                        getattr(self, name)()
                return
        if any(path == pattern for _, pattern, _, _ in ROUTES):
            return self.error(405, "Method not allowed.")
        if self.command == "GET":
            file = ROOT / "web" / ("index.html" if path == "/" else path.lstrip("/"))
            if file.parent == ROOT / "web" and file.suffix in TYPES and file.is_file():
                return self.reply(200, file.read_bytes(), TYPES[file.suffix])
        self.error(404, "Not found.")

    do_GET = do_POST = do_PUT = do_DELETE = handle_request

    # ---------- local API ----------

    def get_info(self):
        r = self.router
        self.reply(200, {"product": "esp-thread-router", "name": r.settings["name"], "id": "a1b2c3",
                         "hostname": "thread-router-b2c3", "version": VERSION, "password_set": r.password is not None,
                         "setup_allowed": r.password is None, "wifi_setup": r.scenario == "wifi"})

    def post_prove(self):
        data = self.json_body()
        if data is None:
            return
        nonce = str(data.get("nonce", ""))
        if len(nonce) != 32 or any(c not in "0123456789abcdefABCDEF" for c in nonce):
            return self.error(400, "Send a nonce of 32 hex characters.")
        token = self.router.tokens.get("integration")
        if not token:
            return self.error(404, "Not found.")
        address = ipaddress.ip_address(self.connection.getsockname()[0]).packed
        message = b"esp-thread-router identity v1" + bytes.fromhex(nonce) + address
        key = hashlib.sha256(token.encode()).digest()
        self.reply(200, {"proof": hmac.new(key, message, hashlib.sha256).hexdigest()})

    def post_setup(self):
        if self.router.password is not None:
            return self.error(409, "A password is already set.")
        data = self.json_body()
        if data is None:
            return
        if not 8 <= len(str(data.get("password", ""))) <= 64:
            return self.error(400, "Use a password of 8 to 64 characters.")
        self.router.password = data["password"]
        self.start_session()

    def post_login(self):
        data = self.json_body()
        if data is None:
            return
        r = self.router
        if time.monotonic() < r.locked_until:
            return self.error(429, "Too many tries. Wait a moment.")
        if r.password is None or data.get("password") != r.password:
            r.failures += 1
            if r.failures >= 5:
                r.locked_until = time.monotonic() + min(5 * 2 ** (r.failures - 5), 900)
            return self.error(401, "Wrong password.")
        r.failures = 0
        self.start_session()

    def get_session(self):
        self.reply(200, {"csrf": self.router.sessions.get(self.session_id(), "")})

    def post_logout(self):
        self.router.sessions.pop(self.session_id(), None)
        self.reply(200, {"ok": True})

    def get_status(self):
        self.reply(200, self.router.status())

    def get_history(self):
        self.reply(200, self.router.history())

    def get_devices(self):
        self.reply(200, self.router.devices())

    def get_topology(self):
        self.reply(200, self.router.topology())

    def accepted(self):
        self.reply(202, {"ok": True})

    def ok(self):
        self.reply(200, {"ok": True})

    def get_events(self):
        self.reply(200, {"uptime_s": self.router.uptime(),
                         "events": [{"uptime_s": t, "text": text} for t, text in self.router.events]})

    def get_thread(self):
        self.reply(200, self.router.thread())

    def post_create(self):
        data = self.json_body()
        if data is None:
            return
        if self.router.has_network and not data.get("replace"):
            return self.error(409, "There is already a Thread network. Confirm to replace it.")
        self.router.has_network = self.router.enabled = True
        self.router.active = SAMPLE_TLVS
        self.ok()

    def post_join(self):
        data = self.json_body()
        if data is None:
            return
        try:
            tlvs = parse_tlvs(str(data.get("dataset", "")))
            if not {0, 1, 2, 5} <= set(tlvs):
                raise ValueError
        except ValueError:
            return self.error(400, "That is not a complete Thread dataset.")
        self.router.has_network = self.router.enabled = True
        self.router.active = data["dataset"]
        self.ok()

    def post_enable(self):
        self.router.enabled = True
        self.ok()

    def post_disable(self):
        self.router.enabled = False
        self.ok()

    def post_leave(self):
        self.router.has_network = self.router.enabled = False
        self.router.active = None
        self.ok()

    def post_dataset(self):
        if not self.router.active:
            return self.error(404, "There is no Thread network.")
        self.reply(200, {"dataset": self.router.active})

    def post_scan(self):
        self.router.scanned = True
        self.accepted()

    def get_scan(self):
        if not getattr(self.router, "scanned", False):
            return self.reply(200, {"state": "none"})
        self.reply(200, {"state": "done", "current": self.router.channel, "suggested": 25, "wifi_channel": 6, "channels": [
            {"channel": c, "rssi": -95 + (c * 7) % 23, "overlaps_wifi": 16 <= c <= 19} for c in range(11, 27)]})

    def post_move(self):
        data = self.json_body()
        if data is not None:
            self.router.channel = int(data.get("channel", 20))
            self.ok()

    def get_radio(self):
        self.reply(200, {"mode": self.router.settings["radio_mode"],
                         "prefer_thread": self.router.scenario == "fair",
                         "cca_threshold": self.router.settings["cca_threshold"], "test": self.router.test})

    def post_test(self):
        data = self.json_body()
        if data is None:
            return
        powered = [d["rloc16"] for d in self.router.devices()["neighbors"] if d["mains_powered"]]
        if data.get("rloc16") not in powered:
            return self.error(409, "Pick a mains powered device of the running Thread network.")
        if self.router.test["running"]:
            return self.error(409, "A test is already running.")
        self.router.test.update(running=True, finished=False, aborted=False, rloc16=data.get("rloc16", 0))
        self.accepted()

    def delete_test(self):
        self.router.test.update(running=False, aborted=True)
        self.ok()

    def get_settings(self):
        self.reply(200, self.router.settings)

    def post_settings(self):
        data = self.json_body()
        if data is None:
            return
        for key, value in data.items():
            if not setting_ok(key, value):
                return self.error(400, f"This setting is not valid: {key}")
        for key, value in data.items():
            if key == "mqtt_password":
                self.router.settings["mqtt_password_set"] = bool(value)
            elif key == "mqtt_ca":
                self.router.settings["mqtt_ca_set"] = bool(value)
            elif key in self.router.settings and type(value) is type(self.router.settings[key]):
                self.router.settings[key] = value
            else:
                return self.error(400, f"This setting is not valid: {key}")
        self.reply(200, {"restart_needed": "board" in data or "external_antenna" in data})

    def get_tokens(self):
        self.reply(200, {name: name in self.router.tokens for name in ("integration", "otbr")})

    def post_tokens(self):
        data = self.json_body()
        if data is None:
            return
        name = data.get("name")
        if name not in ("integration", "otbr"):
            return self.error(400, "Unknown kind of token.")
        token = self.router.tokens[name] = secrets.token_hex(32)
        out = {"token": token}
        if name == "otbr":
            out["url"] = f"http://ha:{token}@{self.headers.get('Host')}"
        self.reply(200, out)

    def delete_token(self):
        name = self.path.rsplit("/", 1)[1]
        if name not in ("integration", "otbr"):
            return self.error(404, "Unknown kind of token.")
        self.router.tokens.pop(name, None)
        self.ok()

    def post_password(self):
        data = self.json_body()
        if data is None:
            return
        if data.get("old") != self.router.password:
            return self.error(403, "The old password is wrong.")
        if len(str(data.get("new", ""))) < 8:
            return self.error(400, "Use a password of 8 to 64 characters.")
        self.router.password = data["new"]
        self.router.sessions.clear()
        self.start_session()

    def post_factory_reset(self):
        data = self.json_body()
        if data is None:
            return
        if data.get("password") != self.router.password:
            return self.error(403, "Wrong password.")
        self.ok()

    def get_wifi(self):
        self.reply(200, {"state": "idle", "ip": "192.0.2.10", "hostname": "thread-router-b2c3"})

    def get_wifi_scan(self):
        self.reply(200, {"networks": [{"ssid": "Home", "rssi": -52, "secure": True},
                                      {"ssid": "Neighbour", "rssi": -80, "secure": True}]})

    def post_wifi(self):
        if self.json_body() is not None:
            self.accepted()

    def get_update(self):
        self.reply(200, self.router.update)

    def post_install(self):
        if not self.router.update["available"]:
            return self.error(409, "The updater is busy.")
        self.router.update.update(state="downloading", progress=40)
        self.accepted()

    def post_upload(self):
        if self.headers.get("Content-Type") != "application/octet-stream":
            return self.error(415, "Send the firmware file as application/octet-stream.")
        self.error(400, "The file is damaged, unsigned or for another device. Nothing was changed.")

    def get_diagnostics(self):
        values = self.router.values()
        self.reply(200, {"product": "esp-thread-router", "version": VERSION, "values": values,
                         "events": [{"uptime_s": t, "text": text} for t, text in self.router.events]},
                   headers={"Content-Disposition": 'attachment; filename="thread-router-diagnostics.json"'})

    # ---------- OTBR endpoints for Home Assistant ----------

    def otbr_actions(self):
        self.reply(200, {"data": []})

    def otbr_ba_id(self):
        self.reply(200, "00112233445566778899aabbccddeeff")

    def otbr_ext_address(self):
        self.reply(200, "aabbccddeeff0011")

    def otbr_version(self):
        self.reply(200, "OPENTHREAD/mock")

    def otbr_get_state(self):
        self.reply(200, "leader" if self.router.enabled else "disabled")

    def otbr_put_state(self):
        self.router.enabled = b"enable" in self.body
        self.reply(200)

    def otbr_delete_node(self):
        self.post_leave_silent()
        self.reply(200)

    def post_leave_silent(self):
        self.router.has_network = self.router.enabled = False
        self.router.active = self.router.pending = None

    def get_dataset(self, pending):
        text = self.router.pending if pending else self.router.active
        if not text:
            return self.reply(204)
        if self.headers.get("Accept", "").startswith("text/plain"):
            return self.reply(200, text, "text/plain")
        fields = dataset_json(text)
        self.reply(200, {"activeDataset": fields, "delay": 300000} if pending else fields)

    def put_dataset(self, pending):
        existing = self.router.pending if pending else self.router.active
        if pending and existing and self.headers.get("If-None-Match") == "*":
            return self.error(412, "A pending change is already waiting.")
        if not pending and self.router.enabled and self.router.has_network:
            return self.error(409, "Switch Thread off before changing the active dataset.")
        try:
            if self.headers.get("Content-Type", "").startswith("text/plain"):
                text = self.body.decode()
                parse_tlvs(text)
            else:
                data = json.loads(self.body)
                text = build_tlvs(data.get("activeDataset", {}) if pending else data, self.router.active)
        except (ValueError, AttributeError):
            return self.error(400, "That is not a valid dataset.")
        if pending:
            self.router.pending = text
        else:
            self.router.active = text
            self.router.has_network = True
        self.reply(200 if existing else 201)

    def otbr_get_active(self):
        self.get_dataset(False)

    def otbr_get_pending(self):
        self.get_dataset(True)

    def otbr_put_active(self):
        self.put_dataset(False)

    def otbr_put_pending(self):
        self.put_dataset(True)

    def otbr_delete_active(self):
        if self.router.enabled and self.router.has_network:
            return self.error(409, "Switch Thread off first.")
        self.router.active = None
        self.router.has_network = False
        self.reply(200)

    def otbr_delete_pending(self):
        self.router.pending = None
        self.reply(200)


V = "/router/v1/"
# The same table as in the firmware; tools/api_test.py compares the two.
ROUTES = [
    ("GET", V + "info", "public", "get_info"),
    ("POST", V + "setup", "public", "post_setup"),
    ("POST", V + "prove", "public", "post_prove"),
    ("POST", V + "login", "public", "post_login"),
    ("GET", V + "session", "owner", "get_session"),
    ("POST", V + "logout", "owner", "post_logout"),
    ("GET", V + "status", "any", "get_status"),
    ("GET", V + "history", "any", "get_history"),
    ("GET", V + "devices", "any", "get_devices"),
    ("GET", V + "topology", "any", "get_topology"),
    ("POST", V + "topology", "any", "accepted"),
    ("GET", V + "events", "any", "get_events"),
    ("GET", V + "thread", "any", "get_thread"),
    ("POST", V + "thread/create", "owner", "post_create"),
    ("POST", V + "thread/join", "owner", "post_join"),
    ("POST", V + "thread/enable", "owner", "post_enable"),
    ("POST", V + "thread/disable", "owner", "post_disable"),
    ("POST", V + "thread/leave", "owner", "post_leave"),
    ("POST", V + "thread/dataset", "owner", "post_dataset"),
    ("POST", V + "channels/scan", "owner", "post_scan"),
    ("GET", V + "channels/scan", "owner", "get_scan"),
    ("POST", V + "channels/move", "owner", "post_move"),
    ("GET", V + "radio", "any", "get_radio"),
    ("POST", V + "radio/test", "owner", "post_test"),
    ("DELETE", V + "radio/test", "owner", "delete_test"),
    ("GET", V + "settings", "owner", "get_settings"),
    ("POST", V + "settings", "owner", "post_settings"),
    ("GET", V + "tokens", "owner", "get_tokens"),
    ("POST", V + "tokens", "owner", "post_tokens"),
    ("DELETE", V + "tokens/*", "owner", "delete_token"),
    ("POST", V + "password", "owner", "post_password"),
    ("POST", V + "restart", "owner", "ok"),
    ("POST", V + "factory_reset", "owner", "post_factory_reset"),
    ("GET", V + "wifi", "setup", "get_wifi"),
    ("GET", V + "wifi/scan", "setup", "get_wifi_scan"),
    ("POST", V + "wifi", "setup", "post_wifi"),
    ("GET", V + "update", "any", "get_update"),
    ("POST", V + "update/check", "any", "accepted"),
    ("POST", V + "update/install", "any", "post_install"),
    ("POST", V + "update/upload", "owner", "post_upload"),
    ("GET", V + "diagnostics", "any", "get_diagnostics"),
    ("GET", "/api/actions", "otbr", "otbr_actions"),
    ("GET", "/node/ba-id", "otbr", "otbr_ba_id"),
    ("GET", "/node/ext-address", "otbr", "otbr_ext_address"),
    ("GET", "/node/coprocessor/version", "otbr", "otbr_version"),
    ("GET", "/node/state", "otbr", "otbr_get_state"),
    ("PUT", "/node/state", "otbr", "otbr_put_state"),
    ("DELETE", "/node", "otbr", "otbr_delete_node"),
    ("GET", "/node/dataset/active", "otbr", "otbr_get_active"),
    ("PUT", "/node/dataset/active", "otbr", "otbr_put_active"),
    ("DELETE", "/node/dataset/active", "otbr", "otbr_delete_active"),
    ("GET", "/node/dataset/pending", "otbr", "otbr_get_pending"),
    ("PUT", "/node/dataset/pending", "otbr", "otbr_put_pending"),
    ("DELETE", "/node/dataset/pending", "otbr", "otbr_delete_pending"),
]


class QuietServer(ThreadingHTTPServer):
    def handle_error(self, request, client_address):
        if not isinstance(sys.exc_info()[1], ConnectionError):  # clients hanging up is normal
            super().handle_error(request, client_address)


def serve(host="127.0.0.1", port=8080, password=None, scenario="fair"):
    """Returns a running server and its router, for tests."""
    handler = type("BoundHandler", (Handler,), {"router": Router(password, scenario)})
    server = QuietServer((host, port), handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, handler.router


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--password")
    parser.add_argument("--scenario", default="fair", choices=["fair", "good", "new", "wifi"])
    args = parser.parse_args()
    server, _ = serve(args.host, args.port, args.password, args.scenario)
    print(f"Mock router at http://{args.host}:{args.port}/")
    try:
        threading.Event().wait()
    except KeyboardInterrupt:
        server.shutdown()


if __name__ == "__main__":
    main()
