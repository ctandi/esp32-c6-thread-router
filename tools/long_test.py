#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Writes a router's restarts, memory and losses to a file, once a minute.

  tools/long_test.py --out long-test.csv [--days 7]

Needs a router set up by tools/board_test.py. The file holds numbers only.
"""

import argparse
import csv
import os
import time

import dev_secrets
from router_client import Router

KEYS = ("uptime", "free_memory", "lowest_free_memory", "lost_messages", "interrupted_by_wifi", "channel_busy",
        "retries", "thread_role", "thread_devices", "wifi_signal", "wifi_reconnects", "temperature", "restart_reason")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", required=True)
    parser.add_argument("--days", type=float, default=7)
    args = parser.parse_args()
    data = dev_secrets.load()
    router = Router(data["board_url"], timeout=10)
    new = not os.path.exists(args.out)
    restarts, last_uptime = 0, None
    end = time.time() + args.days * 86400
    with open(args.out, "a", newline="") as file:
        writer = csv.writer(file)
        if new:
            writer.writerow(("time", "reachable", "restarts_seen") + KEYS)
        while time.time() < end:
            row = [time.strftime("%Y-%m-%d %H:%M:%S"), 0, restarts]
            try:
                # The token changes if the tests create a new one.
                token = dev_secrets.load()["board_token"]
                status, body, _ = router.api("GET", "status", headers={"Authorization": "Bearer " + token})
                if status == 200:
                    values = body["values"]
                    if last_uptime is not None and values["uptime"] < last_uptime:
                        restarts += 1
                    last_uptime = values["uptime"]
                    row = [row[0], 1, restarts] + [values.get(key) for key in KEYS]
            except (OSError, ValueError, KeyError):
                pass
            writer.writerow(row)
            file.flush()
            time.sleep(60)


if __name__ == "__main__":
    main()
