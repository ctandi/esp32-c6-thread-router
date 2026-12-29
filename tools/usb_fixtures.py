#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Saves real answers of the border router's web API from the simulation (tools/usb_sim.py),
for the tests of the Home Assistant integration. Start the simulation first.

The network is simulated and new on every start. The operational dataset, which holds the
network key, is never asked for.
"""

import json
import pathlib
import time
import urllib.request

API = "http://127.0.0.1:18081"
OUT = pathlib.Path(__file__).resolve().parent.parent / "tests" / "fixtures" / "otbr"
TYPES = ["extAddress", "rloc16", "mode", "route", "macCounters", "mleCounters", "childTable",
         "children", "routerNeighbors", "connectivity"]


def get(path):
    request = urllib.request.Request(API + path, headers={"Accept": "application/vnd.api+json"
                                                         if path.startswith("/api") else "application/json"})
    with urllib.request.urlopen(request, timeout=10) as response:
        return json.load(response)


def task(kind, attributes):
    body = json.dumps({"data": [{"type": kind, "attributes": attributes}]}).encode()
    request = urllib.request.Request(API + "/api/actions", data=body, method="POST",
                                     headers={"Content-Type": "application/vnd.api+json",
                                              "Accept": "application/vnd.api+json"})
    with urllib.request.urlopen(request, timeout=10) as response:
        done = json.load(response)["data"][0]["id"]
    for _ in range(60):
        time.sleep(1)
        status = get(f"/api/actions/{done}")["data"]["attributes"]["status"]
        if status in ("completed", "stopped", "failed"):
            return status
    return "no answer"


def main():
    print("devices:", task("updateDeviceCollectionTask",
                            {"maxAge": 5, "maxRetries": 3, "deviceCount": 4, "timeout": 30}))
    devices = get("/api/devices")
    for device in devices["data"]:
        if device["attributes"].get("role") in ("router", "leader"):
            print(device["id"], task("getNetworkDiagnosticTask",
                                     {"destination": device["id"], "types": TYPES, "timeout": 20}))
    answers = {"node": get("/node"), "coprocessor_version": get("/node/coprocessor/version"),
               "devices": devices, "diagnostics": get("/api/diagnostics")}
    OUT.mkdir(parents=True, exist_ok=True)
    for name, data in answers.items():
        (OUT / f"{name}.json").write_text(json.dumps(data, indent=2) + "\n")
        print("saved", name)


if __name__ == "__main__":
    main()
