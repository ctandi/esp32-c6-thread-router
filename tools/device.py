#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Talk to a connected router over USB: Wi-Fi setup (Improv) and serial log.

  tools/device.py info
  tools/device.py provision          # reads ~/.config/esp-thread-router/dev.json
  tools/device.py monitor --seconds 60 [--out FILE]
  tools/device.py reset

Wi-Fi names and passwords are never printed.
"""

import argparse
import json
import os
import sys
import time

import serial  # pyserial

CONFIG_DIR = os.path.expanduser("~/.config/esp-thread-router")
HEADER = b"IMPROV\x01"
CURRENT_STATE, ERROR_STATE, RPC, RPC_RESULT = 1, 2, 3, 4
CMD_WIFI, CMD_STATE, CMD_INFO, CMD_SCAN = 1, 2, 3, 4
PROVISIONING, PROVISIONED = 3, 4


def open_port(name):
    """Opens the port. On Linux this restarts a XIAO ESP32-C6, so do not use it to just have a look."""
    port = serial.Serial()
    port.port = name
    port.baudrate = 115200
    port.timeout = 0.2
    port.dtr = False
    port.rts = False
    port.open()
    return port


def reset(port):
    """Restarts the board, like the reset button."""
    port.dtr = False
    port.rts = True
    time.sleep(0.2)
    port.rts = False


def frame(kind, data):
    body = HEADER + bytes([kind, len(data)]) + data
    return body + bytes([sum(body) & 0xFF]) + b"\n"


def parse_strings(data):
    """Splits an RPC result into its command and strings."""
    command, total, rest = data[0], data[1], data[2:]
    strings = []
    while rest and total:
        length = rest[0]
        strings.append(rest[1 : 1 + length].decode(errors="replace"))
        rest = rest[1 + length :]
    return command, strings


class Improv:
    def __init__(self, port):
        self.port = port
        self.buffer = b""

    def send(self, command, data=b""):
        self.port.write(frame(RPC, bytes([command, len(data)]) + data))

    def read(self, timeout):
        """Yields (type, data) for every message until the timeout."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.buffer += self.port.read(256)
            while True:
                start = self.buffer.find(HEADER)
                if start < 0:
                    self.buffer = self.buffer[-len(HEADER) :]
                    break
                message = self.buffer[start:]
                if len(message) < 10 or len(message) < 10 + message[8]:
                    self.buffer = message
                    break
                size = 10 + message[8]
                self.buffer = message[size:]
                if sum(message[: size - 1]) & 0xFF == message[size - 1]:
                    yield message[7], message[9 : size - 1]

    def info(self, timeout=15):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.send(CMD_INFO)
            for kind, data in self.read(1.5):
                if kind == RPC_RESULT and data[0] == CMD_INFO:
                    return parse_strings(data)[1]
        return None

    def state(self, timeout=5):
        self.send(CMD_STATE)
        state, url = None, None
        for kind, data in self.read(timeout):
            if kind == CURRENT_STATE:
                state = data[0]
                if state != PROVISIONED:
                    break
            elif kind == RPC_RESULT and data[0] == CMD_STATE:
                strings = parse_strings(data)[1]
                url = strings[0] if strings else None
                break
        return state, url

    def provision(self, ssid, password, timeout=40):
        s, p = ssid.encode(), password.encode()
        self.send(CMD_WIFI, bytes([len(s)]) + s + bytes([len(p)]) + p)
        for kind, data in self.read(timeout):
            if kind == ERROR_STATE and data[0]:
                return False, None
            if kind == RPC_RESULT and data[0] == CMD_WIFI:
                strings = parse_strings(data)[1]
                return True, strings[0] if strings else None
        return False, None


def dev_config():
    with open(os.path.join(CONFIG_DIR, "dev.json"), encoding="utf-8") as file:
        return json.load(file)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["info", "state", "provision", "monitor", "reset"])
    parser.add_argument("--port", default="/dev/ttyACM0")
    parser.add_argument("--seconds", type=float, default=30)
    parser.add_argument("--out")
    args = parser.parse_args()
    port = open_port(args.port)

    if args.action == "reset":
        reset(port)
        return 0
    if args.action == "monitor":
        end = time.monotonic() + args.seconds
        out = open(args.out, "a", encoding="utf-8") if args.out else sys.stdout
        while time.monotonic() < end:
            line = port.readline()
            if line:
                out.write(time.strftime("%H:%M:%S ") + line.decode(errors="replace").rstrip() + "\n")
                out.flush()
        return 0

    improv = Improv(port)
    if args.action == "info":
        info = improv.info()
        print(info if info else "no answer")
        return 0 if info else 1
    if args.action == "state":
        state, url = improv.state()
        print(f"state={state} url={url}")
        return 0 if state else 1
    config = dev_config()
    if not improv.info():
        print("no answer")
        return 1
    ok, url = improv.provision(config["wifi_ssid"], config["wifi_password"])
    print(f"Wi-Fi accepted, router at {url}" if ok else "Wi-Fi setup failed")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
