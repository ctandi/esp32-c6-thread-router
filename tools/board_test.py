#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Tests that need the development board on USB (docs/PLAN.md, M2 to M5).

  tools/board_test.py builds      # make the test firmware variants (no board needed)
  tools/board_test.py setup       # ERASES the board, then sets it up from nothing
  tools/board_test.py restarts 50
  tools/board_test.py outage      # the Wi-Fi network disappears for three minutes
  tools/board_test.py updates     # good, wrongly signed, damaged, interrupted, crashing, without Wi-Fi
  tools/board_test.py trial DIR   # runs firmware/DIR as a fresh update; no login, settings stay
  tools/board_test.py slots       # which slot is accepted or rejected (restarts the board)
  tools/board_test.py restore     # back to the firmware from before the trial

Addresses, passwords and tokens stay in ~/.config/esp-thread-router/ and are not printed.
The test builds allow updates over plain HTTP. Never publish them.
"""

import binascii
import functools
import hashlib
import http.server
import json
import os
import pathlib
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

import dev_secrets
import device
from router_client import Router

REPO = pathlib.Path(__file__).resolve().parent.parent
FIRMWARE = REPO / "firmware"
PORT = "/dev/ttyACM0"
UPDATE_PORT = 8766
WORK = FIRMWARE / "build-files"  # what the update server hands out

# name: (version, extra settings)
VARIANTS = {
    "test": ("0.1.0-test.1", ""),
    "good": ("0.1.0-test.2", ""),
    "crash": ("0.1.0-test.3", "CONFIG_ROUTER_TEST_CRASH=y"),
    "outage": ("0.1.0-test.4", "CONFIG_ROUTER_TEST_WIFI_OUTAGE=180"),
    "nowifi": ("0.1.0-test.5", "CONFIG_ROUTER_TEST_NO_WIFI=y"),
}

# Where the boot loader keeps which of the two firmware slots to start, and in what state.
OTADATA, OTADATA_SIZE = 0x9000, 0x2000
SLOTS = (0x10000, 0x200000)
NEW, EMPTY = 0, 0xFFFFFFFF
STATES = {0: "new", 1: "testing itself", 2: "accepted", 3: "rejected by the self-test", 4: "undone by a restart",
          EMPTY: "not set"}
OTADATA_COPY = WORK / "otadata-before.bin"

failures = []


def check(name, condition, detail=""):
    print(("PASS " if condition else "FAIL ") + name + (f"  ({detail})" if detail else ""), flush=True)
    if not condition:
        failures.append(name)


def signed(name):
    return FIRMWARE / f"build-{name}" / "esp-thread-router-signed.bin"


def builds():
    for name, (version, setting) in VARIANTS.items():
        folder = FIRMWARE / f"build-{name}"
        folder.mkdir(exist_ok=True)
        (folder / "test.defaults").write_text(f"CONFIG_ESP_HTTPS_OTA_ALLOW_HTTP=y\n{setting}\n")
        env = dict(os.environ, BUILD_DIR=f"build-{name}", ROUTER_VERSION=version,
                   IDF_EXTRA_ARGS=f"-D SDKCONFIG=build-{name}/sdkconfig "
                                  f"-D SDKCONFIG_DEFAULTS=sdkconfig.defaults;build-{name}/test.defaults")
        log = folder / "build.log"
        with open(log, "w") as out:
            code = subprocess.run([str(REPO / "tools/build.sh")], env=env, stdout=out, stderr=out).returncode
        check(f"build {name} ({version})", code == 0, "" if code == 0 else str(log))


# ---------- the board ----------

def usb_reset():
    port = device.open_port(PORT)
    device.reset(port)
    port.close()


def flash(folder, erase=False):
    """Writes a build over USB. Without erase, settings and the Thread network stay."""
    build = FIRMWARE / folder
    esptool = shutil.which("esptool") or shutil.which("esptool.py")
    base = [esptool, "--chip", "esp32c6", "-p", PORT]
    if erase:
        subprocess.run(base + ["erase_flash"], check=True, capture_output=True)
    subprocess.run(base + ["-b", "460800", "write_flash", "--flash_size", "4MB",
                           "0x0", str(build / "bootloader/bootloader.bin"),
                           "0x8000", str(build / "partition_table/partition-table.bin"),
                           "0x9000", str(build / "ota_data_initial.bin"),
                           "0x10000", str(build / "esp-thread-router-signed.bin")], check=True, capture_output=True)


# ---------- trying a build as an update, over USB ----------
#
# Needs no login and keeps settings and the Thread network. The build goes into the unused slot,
# marked as a fresh update, so the router runs its self-test on it. Do not touch the USB port
# until the test is over: any restart undoes a firmware that is still testing itself.

def esptool(*arguments, after="hard_reset"):
    tool = shutil.which("esptool") or shutil.which("esptool.py")
    subprocess.run([tool, "--chip", "esp32c6", "-p", PORT, "-b", "460800", "--after", after, *map(str, arguments)],
                   check=True, capture_output=True)


def read_otadata():
    WORK.mkdir(exist_ok=True)
    path = WORK / "otadata.bin"
    esptool("read_flash", OTADATA, OTADATA_SIZE, path)
    return path.read_bytes()


def checksum(sequence):
    return binascii.crc32(struct.pack("<I", sequence), 0xFFFFFFFF)


def entries(data):
    """For each of the two records: (sequence, state), or None if it is empty."""
    result = []
    for offset in (0, 0x1000):
        sequence, state, crc = struct.unpack_from("<I20xII", data, offset)
        result.append((sequence, state) if sequence != EMPTY and crc == checksum(sequence) else None)
    return result


def slot_of(sequence):
    return (sequence - 1) % 2


def show_slots():
    for entry in entries(read_otadata()):
        if entry:
            print(f"slot {slot_of(entry[0])}: {STATES.get(entry[1], entry[1])} (update number {entry[0]})")


def trial(folder):
    before = read_otadata()
    found = entries(before)
    usable = [(e[0], i) for i, e in enumerate(found) if e and e[1] not in (3, 4)]
    if not usable:
        sys.exit("the board has no record of the running firmware")
    running_sequence, running_record = max(usable)
    OTADATA_COPY.write_bytes(before)
    target = 1 - slot_of(running_sequence)
    sequence = max(e[0] for e in found if e) + 1
    while slot_of(sequence) != target:
        sequence += 1
    record = 1 - running_record
    data = bytearray(before[record * 0x1000 : (record + 1) * 0x1000])
    data[:32] = struct.pack("<I20sII", sequence, b"\xff" * 20, NEW, checksum(sequence))
    path = WORK / "otadata-new.bin"
    path.write_bytes(data)
    # The board stays in the loader between the two writes, so it starts the new build exactly once.
    esptool("write_flash", SLOTS[target], FIRMWARE / folder / "esp-thread-router-signed.bin", after="no_reset")
    esptool("write_flash", OTADATA + record * 0x1000, path)
    print(f"{folder} is starting from slot {target} as a new update")


def restore():
    """Goes back to the firmware that ran before the last trial."""
    esptool("write_flash", OTADATA, OTADATA_COPY)
    print("back to the firmware from before the trial")


def url():
    return dev_secrets.load()["board_url"]


def wait_for(function, seconds, pause=2):
    """Returns the first true value of function(), or None after the time is up."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            value = function()
            if value:
                return value
        except (OSError, ValueError, KeyError, RuntimeError):
            pass
        time.sleep(pause)
    return None


def status():
    """Reads all values with the integration token, which survives restarts."""
    token = dev_secrets.load()["board_token"]
    code, body, _ = Router(url(), timeout=5).api("GET", "status", headers={"Authorization": "Bearer " + token})
    return body if code == 200 else None


def running(version=None, uptime_below=None):
    body = status()
    if not body or (version and body["version"] != version):
        return None
    values = body["values"]
    if uptime_below is not None and values["uptime"] >= uptime_below:
        return None
    return body if values["thread_role"] in ("leader", "router", "child") else None


def owner():
    router = Router(url(), timeout=90)
    wait_for(lambda: router.log_in(dev_secrets.get("router_password")) or True, 400, pause=15)
    return router


# ---------- tests ----------

def ensure_token():
    """api_test.py revokes the stored token, so make a new one if it no longer works."""
    if dev_secrets.load().get("board_token") and wait_for(status, 20):
        return
    router = owner()
    data = dev_secrets.load()
    data["board_token"] = router.api("POST", "tokens", {"name": "integration"})[1]["token"]
    dev_secrets.save(data)


def setup():
    signed_build = FIRMWARE / "build/esp-thread-router-signed.bin"
    check("there is a signed build", signed_build.exists())
    start = time.monotonic()
    flash("build", erase=True)
    print(f"erased and written in {time.monotonic() - start:.0f} s")
    start = time.monotonic()
    port = device.open_port(PORT)
    improv = device.Improv(port)
    check("the board answers on USB", bool(improv.info(timeout=30)))
    config = device.dev_config()
    ok, address = improv.provision(config["wifi_ssid"], config["wifi_password"])
    port.close()
    check("Wi-Fi setup over USB", ok and bool(address))
    if failures:
        return
    data = dev_secrets.load()
    data["board_url"] = address.rstrip("/")
    dev_secrets.save(data)
    time.sleep(10)  # the router restarts into normal operation shortly after the Wi-Fi setup
    check("the web page answers", bool(wait_for(lambda: Router(url(), timeout=5).api("GET", "info")[0] == 200, 90)))
    router = owner()
    code, body, _ = router.api("POST", "thread/create", {"name": "ETR-Test"})
    check("a network is created", code in (200, 202), str(code) + " " + ("" if code < 300 else str(body)))
    data = dev_secrets.load()
    data["board_token"] = router.api("POST", "tokens", {"name": "integration"})[1]["token"]
    dev_secrets.save(data)
    body = wait_for(running, 120)
    check("Thread is up on the new network", bool(body))
    if body:
        values = body["values"]
        print(f"from empty flash to working network: {time.monotonic() - start:.0f} s, channel "
              f"{values['thread_channel']}, Wi-Fi channel {values['wifi_channel']}, "
              f"free memory {values['free_memory']} B")


def restarts(count):
    times, lowest, reasons = [], [], set()
    ensure_token()
    before = status()["values"]
    for i in range(1, count + 1):
        usb_reset()
        start = time.monotonic()
        time.sleep(3)
        body = wait_for(lambda: running(uptime_below=200), 180)
        if not body:
            check(f"restart {i}", False, "not back within 3 minutes")
            break
        times.append(time.monotonic() - start)
        lowest.append(body["values"]["free_memory"])
        reasons.add(body["values"]["restart_reason"])
        same = body["values"]["thread_network_name"] == before["thread_network_name"]
        if not same:
            check(f"restart {i}", False, "the network changed")
        print(f"restart {i}: back after {times[-1]:.0f} s", flush=True)
    if times:
        check(f"{count} restarts", len(times) == count,
              f"{len(times)} done, back after {min(times):.0f} to {max(times):.0f} s, average "
              f"{sum(times) / len(times):.0f} s, free memory at least {min(lowest)} B, "
              f"restart reasons: {', '.join(sorted(reasons))}")


def outage():
    ensure_token()
    flash("build-outage")
    lines, gone, back, restarted = [], None, None, 0
    port = device.open_port(PORT)
    device.reset(port)
    end = time.monotonic() + 700
    while time.monotonic() < end and back is None:
        line = port.readline().decode(errors="replace").strip()
        if not line:
            continue
        lines.append(f"{time.strftime('%H:%M:%S')} {line}")
        if "Test: the Wi-Fi network is gone now" in line:
            gone = time.monotonic()
        if "Test: the Wi-Fi network is back" in line:
            returned = time.monotonic()
        if gone and "net_wifi: Address:" in line:
            back = time.monotonic()
        if "ESP-ROM:" in line:
            restarted += 1
        if gone and " status " in line:
            print(line[line.index("status"):], flush=True)
    port.close()
    (FIRMWARE / "build-outage" / "serial.log").write_text("\n".join(lines) + "\n")
    check("the network disappeared", gone is not None)
    check("Wi-Fi came back by itself", back is not None,
          f"{back - returned:.0f} s after the network returned" if back else "not within the time limit")
    check("the router did not restart", restarted <= 1)
    check("Thread kept working", bool(wait_for(running, 60)))


# ---------- updates ----------

class Server:
    """Serves the update list and firmware files to the board."""

    def __init__(self):
        WORK.mkdir(exist_ok=True)
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(WORK))
        handler.log_message = lambda *args: None
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.connect((url().split("//")[1].split(":")[0], 80))
            self.address = probe.getsockname()[0]
        self.server = http.server.ThreadingHTTPServer((self.address, UPDATE_PORT), handler)
        self.server.handle_error = lambda *args: None
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def offer(self, version, data, sha256=None):
        (WORK / "firmware.bin").write_bytes(data)
        (WORK / "beta.json").write_text(json.dumps({
            "version": version, "url": "firmware.bin", "size": len(data),
            "sha256": sha256 or hashlib.sha256(data).hexdigest(), "notes": "Test update"}))


def update_state(router):
    return router.api("GET", "update")[1]


def install(router, expect_version=None, seconds=600):
    """Starts an update and waits for it to fail or for the new version to run."""
    code = router.api("POST", "update/install")[0]
    if code != 202:
        return f"install gave {code}", 0
    start = time.monotonic()
    while time.monotonic() - start < seconds:
        time.sleep(3)
        try:
            state = update_state(router)
            if isinstance(state, dict) and state.get("state") == "failed":
                return state["error"], time.monotonic() - start
            if expect_version and running(version=expect_version):
                return "", time.monotonic() - start
        except (OSError, ValueError):
            pass
    return "timeout", time.monotonic() - start


def upload(router, data):
    try:
        code, body, _ = router.request("POST", "/router/v1/update/upload", raw=data,
                                       headers={"Content-Type": "application/octet-stream"})
    except OSError as error:
        return 0, type(error).__name__
    return code, body.get("error", "") if isinstance(body, dict) else body


def unchanged(version):
    """Still the same version. Waits first: an accepted file only restarts the board after a moment."""
    time.sleep(10)
    return bool(wait_for(lambda: running(version=version), 30))


def throwaway_signature():
    """The good build, signed with a key the router does not know."""
    folder = WORK / "other-key"
    folder.mkdir(parents=True, exist_ok=True)
    shutil.copy(FIRMWARE / "build-good/esp-thread-router.bin", folder / "app.bin")
    subprocess.run(["docker", "run", "--rm", "-u", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp",
                    "-v", f"{folder}:/w", "-w", "/w", "espressif/idf:v5.5.7", "sh", "-c",
                    "espsecure.py generate_signing_key --version 2 --scheme rsa3072 key.pem >/dev/null && "
                    "espsecure.py sign_data --version 2 --keyfile key.pem --output app-signed.bin app.bin"],
                   check=True, capture_output=True)
    data = (folder / "app-signed.bin").read_bytes()
    shutil.rmtree(folder)
    return data


def updates():
    for name in ("test", "good", "crash", "nowifi"):
        if not signed(name).exists():
            sys.exit("run tools/board_test.py builds first")
    base, good, crash = (VARIANTS[n][0] for n in ("test", "good", "crash"))
    ensure_token()
    flash("build-test")
    check("the test firmware runs", bool(wait_for(lambda: running(version=base), 180)))
    server = Server()
    router = owner()
    code = router.api("POST", "settings", {"update_url": f"http://{server.address}:{UPDATE_PORT}",
                                           "update_beta": True, "update_check": False})[0]
    check("the board accepts the test update address", code == 200, str(code))

    image = signed("good").read_bytes()
    other_key = throwaway_signature()
    server.offer(good, other_key)
    error, _ = install(router, seconds=300)
    check("a download signed with another key is refused", "signature" in error.lower(), error)
    check("... and nothing changed", unchanged(base))

    damaged = bytearray(image)
    damaged[len(damaged) // 2] ^= 0xFF
    server.offer(good, bytes(damaged))
    error, _ = install(router, seconds=300)
    check("a damaged download is refused", bool(error) and error != "timeout", error)
    check("... and nothing changed", unchanged(base))

    server.offer("99.0.0", image)
    error, _ = install(router, seconds=300)
    check("a release offered under another version number is refused", "version" in error.lower(), error)
    check("... and nothing changed", unchanged(base))

    server.offer(good, image, sha256="0" * 64)
    error, _ = install(router, seconds=300)
    check("a download with the wrong checksum is refused", "checksum" in error.lower(), error)
    check("... and nothing changed", unchanged(base))

    # Each unsigned file follows a signed attempt for the same program, whose signature must
    # not be reused.
    unsigned = (FIRMWARE / "build-good/esp-thread-router.bin").read_bytes()
    foreign = (FIRMWARE / "build-crash/esp-thread-router.bin").read_bytes()
    for label, data in (("signed with another key", other_key), ("damaged", bytes(damaged)),
                        ("without a signature", unsigned), ("of another program without a signature", foreign)):
        code, text = upload(router, data)
        check(f"an uploaded file {label} is refused", code == 400, f"{code} {text}")
    check("... and nothing changed", unchanged(base))

    server.offer(good, image)
    router.api("POST", "update/install")
    def halfway():
        state = update_state(router)
        return state.get("state") == "downloading" and 20 <= state.get("progress", 0) <= 80 and state["progress"]

    progress = wait_for(halfway, 300, pause=1)
    check("the download is running", bool(progress), f"{progress} %")
    usb_reset()
    time.sleep(3)
    check("a reset during the download changes nothing", bool(wait_for(lambda: running(version=base, uptime_below=200), 180)))
    router = owner()

    server.offer(good, image)
    error, seconds = install(router, expect_version=good)
    check("a good update is installed", error == "", error or f"{seconds:.0f} s including the restart")
    router = owner()
    passed = wait_for(lambda: update_state(router).get("testing") is False, 700, pause=10)
    events = [e["text"] for e in router.api("GET", "events")[1]["events"]]
    check("it passes its self-test", bool(passed) and any("passed its self-test" in e for e in events))

    server.offer(crash, signed("crash").read_bytes())
    error, _ = install(router, seconds=60)
    check("the crashing firmware is downloaded", error == "timeout", error)
    body = wait_for(lambda: running(version=good, uptime_below=300), 240)
    check("a firmware that crashes is undone", bool(body),
          body["values"]["restart_reason"] if body else "the old version did not come back")

    router = owner()
    server.offer(VARIANTS["nowifi"][0], signed("nowifi").read_bytes())
    error, _ = install(router, seconds=60)
    check("the firmware without Wi-Fi is downloaded", error == "timeout", error)
    start = time.monotonic()
    body = wait_for(lambda: running(version=good, uptime_below=300), 900, pause=10)
    check("a firmware that cannot connect to Wi-Fi is undone", bool(body),
          f"back after {time.monotonic() - start + 60:.0f} s" if body else "the old version did not come back")

    router = owner()
    code, text = upload(router, signed("test").read_bytes())
    check("a signed file can be uploaded by hand", code == 200, f"{code} {text}")
    check("the uploaded version runs", bool(wait_for(lambda: running(version=base, uptime_below=200), 240)))
    router = owner()
    router.api("POST", "settings", {"update_url": "", "update_check": True})
    server.server.shutdown()


def main():
    actions = {"builds": builds, "setup": setup, "outage": outage, "updates": updates, "slots": show_slots,
               "restore": restore}
    if len(sys.argv) == 3 and sys.argv[1] == "restarts":
        restarts(int(sys.argv[2]))
    elif len(sys.argv) == 3 and sys.argv[1] == "trial":
        trial(sys.argv[2])
    elif len(sys.argv) == 2 and sys.argv[1] in actions:
        actions[sys.argv[1]]()
    else:
        print(__doc__)
        return 2
    print(f"{len(failures)} failed" if failures else "All passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
