#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Compares the radio modes with a second Thread board (docs/PLAN.md, section 2).

The second board is an ESP32-C6 or ESP32-H2 with the OpenThread command line
(ESP-IDF example "openthread/ot_cli") on its own USB port. The script joins it
to the router's network, pings the router from it in each mode and restores the
router's setting.

  tools/radio_bench.py --partner /dev/ttyACM1 [--pings 600] [--rounds 2]

NOT YET RUN: no second board was available when this was written.
"""

import argparse
import re
import time

import serial  # pyserial

import dev_secrets
from router_client import Router

MODES = ("balanced", "prefer_thread")


class Cli:
    """The OpenThread command line on the second board."""

    def __init__(self, port):
        self.port = serial.Serial(port, 115200, timeout=0.5)

    def run(self, command, until=r"Done|Error", timeout=15):
        self.port.reset_input_buffer()
        self.port.write((command + "\r\n").encode())
        out, end = "", time.monotonic() + timeout
        while time.monotonic() < end:
            out += self.port.read(512).decode(errors="replace")
            if re.search(until, out):
                return out
        raise RuntimeError(f"no answer to '{command.split()[0]}'")  # never print the dataset


def leader_address(dataset_hex):
    """The address of the network's leader, from the mesh-local prefix in the dataset."""
    data, i = bytes.fromhex(dataset_hex), 0
    while i + 2 <= len(data):
        if data[i] == 7:
            groups = [data[i + 2 + j : i + 4 + j].hex() for j in range(0, 8, 2)]
            return ":".join(groups) + ":0:ff:fe00:fc00"
        i += 2 + data[i + 1]
    raise RuntimeError("the dataset has no mesh-local prefix")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--partner", required=True)
    parser.add_argument("--pings", type=int, default=600)
    parser.add_argument("--rounds", type=int, default=2)
    args = parser.parse_args()

    router = Router(dev_secrets.load()["board_url"])
    router.log_in(dev_secrets.get("router_password"))
    before = router.api("GET", "settings")[1]["radio_mode"]
    status, body, _ = router.api("POST", "thread/dataset", {})
    if status != 200:
        raise SystemExit("the router has no Thread network")

    partner = Cli(args.partner)
    for command in ("thread stop", "ifconfig down", f"dataset set active {body['dataset']}",
                    "routereligible disable", "ifconfig up", "thread start"):
        partner.run(command)
    for _ in range(60):
        if "child" in partner.run("state"):
            break
        time.sleep(1)
    else:
        raise SystemExit("the second board did not join")

    target = leader_address(body["dataset"])
    totals = {mode: [0, 0] for mode in MODES}
    try:
        for number in range(args.rounds):
            for mode in MODES:
                router.api("POST", "settings", {"radio_mode": mode})
                time.sleep(10)
                out = partner.run(f"ping {target} 32 {args.pings} 0.5", until=r"packets transmitted[^\n]*\n",
                                  timeout=args.pings * 0.5 + 60)
                sent, received = map(int, re.search(r"(\d+) packets transmitted, (\d+) packets received", out).groups())
                totals[mode][0] += sent
                totals[mode][1] += received
                print(f"round {number + 1}, {mode}: {sent - received} of {sent} lost", flush=True)
    finally:
        router.api("POST", "settings", {"radio_mode": before})
        partner.run("thread stop")

    print("\n| Radio mode | Pings | Lost | Loss |\n|---|---|---|---|")
    for mode, (sent, received) in totals.items():
        if sent:
            print(f"| {mode} | {sent} | {sent - received} | {(sent - received) / sent:.1%} |")


if __name__ == "__main__":
    main()
