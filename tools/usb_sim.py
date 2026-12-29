#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Starts and stops the simulated border router for testing USB mode without hardware.

    tools/usb_sim.py start [--network NAME] [--name NAME]
    tools/usb_sim.py stop [--name NAME]

Home Assistant's app image runs otbr-agent with OpenThread's simulated radio, plus three
simulated Thread devices (tools/usb_sim/controller.py). The web API is at
http://127.0.0.1:18081 and the control interface at http://127.0.0.1:19090.
"""

import argparse
import pathlib
import subprocess
import sys
import time
import urllib.error
import urllib.request

HERE = pathlib.Path(__file__).resolve().parent / "usb_sim"
IMAGE = "etr-usb-sim"
NETWORK = "etr-usb-sim"  # with IPv6, which Docker's default network lacks
API = "http://127.0.0.1:18081"
CONTROL = "http://127.0.0.1:19090"


def docker(*args, **kwargs):
    return subprocess.run(["docker", *args], check=True, **kwargs)


def start(name="etr-usb-sim", network=None):
    docker("build", "-q", "-t", IMAGE, str(HERE), stdout=subprocess.DEVNULL)
    stop(name)
    if not network:
        network = NETWORK
        if subprocess.run(["docker", "network", "inspect", NETWORK], capture_output=True, check=False).returncode:
            docker("network", "create", "--ipv6", NETWORK, stdout=subprocess.DEVNULL)
    # Its own network, not the computer's: nothing of the test reaches the home network.
    args = ["run", "-d", "--rm", "--name", name, "--cap-add", "NET_ADMIN", "--device", "/dev/net/tun",
            "--sysctl", "net.ipv6.conf.all.disable_ipv6=0", "--sysctl", "net.ipv6.conf.all.forwarding=1",
            "-p", "127.0.0.1:18081:8081", "-p", "127.0.0.1:19090:9090",
            "-v", f"{HERE / 'controller.py'}:/controller.py:ro", "--entrypoint", "python3", "--network", network]
    docker(*args, IMAGE, "/controller.py", stdout=subprocess.DEVNULL)
    end = time.time() + 240
    while time.time() < end:
        try:
            urllib.request.urlopen(CONTROL + "/ready", timeout=5)
            return
        except (urllib.error.URLError, OSError):
            running = subprocess.run(["docker", "ps", "-q", "-f", f"name=^{name}$"], capture_output=True, text=True)
            if not running.stdout.strip():
                sys.exit("The simulation stopped while starting")
            time.sleep(2)
    docker("logs", "--tail", "20", name)
    sys.exit("The simulation did not become ready")


def stop(name="etr-usb-sim"):
    subprocess.run(["docker", "rm", "-f", name], capture_output=True, check=False)


def remove_network():
    subprocess.run(["docker", "network", "rm", NETWORK], capture_output=True, check=False)


def control(path, command=""):
    """Runs a command on a simulated device, or stops and starts one."""
    request = urllib.request.Request(CONTROL + path, data=command.encode(), method="POST")
    with urllib.request.urlopen(request, timeout=200) as response:
        return response.read().decode()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("action", choices=["start", "stop"])
    parser.add_argument("--name", default="etr-usb-sim")
    parser.add_argument("--network")
    args = parser.parse_args()
    if args.action == "start":
        start(args.name, args.network)
        print(f"Ready: web API {API}, control {CONTROL}")
    else:
        stop(args.name)
        remove_network()


if __name__ == "__main__":
    main()
