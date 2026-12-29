#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Puts together the GitHub Pages site: the web flasher, the guides and the update lists.

  tools/build_site.py OUTPUT --flasher DIR          # releases from GitHub
  tools/build_site.py OUTPUT --flasher DIR --local VERSION DIR   # one set of local files, for tests
  tools/build_site.py ... --offer-usb               # with USB mode, to test it while it is switched off

--flasher is the dist/web folder of the esp-web-tools package. Needs the markdown package.
"""

import argparse
import hashlib
import json
import pathlib
import re
import shutil
import subprocess
import tempfile

import generate_boards
import site_pages

ROOT = pathlib.Path(__file__).resolve().parent.parent
PARTS = (("bootloader.bin", 0x0), ("partition-table.bin", 0x8000), ("ota_data_initial.bin", 0x9000))
APP_OFFSET = 0x10000
NOTES_MAX = 250

# USB mode: the board is only the radio of a border router that runs in Home Assistant.
# Switched off until the 24-hour test on a real board has passed (docs/PLAN-usb.md, U7).
OFFER_USB = False
RADIO_BOOTLOADER = "radio-bootloader.bin"


def radio_name(version):
    # Never a name the Wi-Fi routers look for: their update list must not contain the radio.
    return f"esp-thread-radio-{version}.bin"


def app_name(version):
    return f"esp-thread-router-{version}.bin"


def write_manifest(folder, version, prefix, board_part, radio=False):
    parts = [{"path": prefix + name, "offset": offset} for name, offset in PARTS]
    if radio:
        # Same partition table as the Wi-Fi firmware, so settings survive switching back.
        parts[0]["path"] = prefix + RADIO_BOOTLOADER
    if board_part:
        parts.append(board_part)
    parts.append({"path": prefix + (radio_name if radio else app_name)(version), "offset": APP_OFFSET})
    manifest = {
        "name": "ESP Thread Router",  # must match what the Wi-Fi firmware answers over USB
        "version": version,
        "new_install_prompt_erase": True,
        "builds": [{"chipFamily": "ESP32-C6", "parts": parts}],
    }
    if radio:
        manifest["name"] = "Thread radio for Home Assistant"
        manifest["new_install_improv_wait_time"] = 0  # the radio asks for no Wi-Fi
    folder.mkdir(exist_ok=True)
    (folder / ("usb.json" if radio else "manifest.json")).write_text(json.dumps(manifest, indent=2) + "\n")


def add_channel(out, channel, version, assets, notes, offer_usb=False):
    """Returns the boards to choose from, or None for a release from before there was a choice,
    and whether the radio firmware of USB mode is offered for this channel."""
    flash = out / "flash" / channel
    flash.mkdir(parents=True)
    for name, _ in PARTS:
        shutil.copy(assets / name, flash / name)
    app = (assets / app_name(version)).read_bytes()
    (flash / app_name(version)).write_bytes(app)
    # Releases from before USB mode have no radio firmware.
    radio = offer_usb and (assets / radio_name(version)).exists() and (assets / RADIO_BOOTLOADER).exists()
    if radio:
        shutil.copy(assets / radio_name(version), flash / radio_name(version))
        shutil.copy(assets / RADIO_BOOTLOADER, flash / RADIO_BOOTLOADER)

    # Only boards this release knows are offered: its firmware would not recognise newer ones.
    boards = None
    if (assets / "boards.json").exists():
        boards = json.loads((assets / "boards.json").read_text(encoding="utf-8"))
        for board in boards:
            if not re.fullmatch(r"[a-z0-9_]{1,31}", board["id"]):
                raise SystemExit("unexpected board id in boards.json")
            folder = flash / board["id"]
            folder.mkdir()
            (folder / "board.bin").write_bytes(generate_boards.board_file(board["number"]))
            part = {"path": "board.bin", "offset": generate_boards.FILE_OFFSET}
            write_manifest(folder, version, "../", part)
            if radio:
                write_manifest(folder, version, "../", part, radio=True)
    else:
        write_manifest(flash, version, "", None)

    update = out / "update"
    update.mkdir(exist_ok=True)
    (update / app_name(version)).write_bytes(app)
    entry = json.dumps({"version": version, "url": app_name(version), "size": len(app),
                        "sha256": hashlib.sha256(app).hexdigest(), "notes": notes[:NOTES_MAX]})
    if len(entry.encode()) >= 2048:  # the firmware reads no more than this
        raise SystemExit("the update list entry is too long")
    (update / f"{channel}.json").write_text(entry + "\n")
    return boards, bool(radio and boards)


def releases():
    """Published releases, newest first."""
    out = subprocess.run(["gh", "release", "list", "--limit", "50", "--json", "tagName,isPrerelease,isDraft"],
                         check=True, capture_output=True, text=True).stdout
    return [r for r in json.loads(out) if not r["isDraft"]]


def summary(tag):
    """The first paragraph of the release notes."""
    body = subprocess.run(["gh", "release", "view", tag, "--json", "body", "--jq", ".body"],
                          check=True, capture_output=True, text=True).stdout.replace("\r", "")
    return " ".join(body.strip().split("\n\n")[0].split())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output")
    parser.add_argument("--flasher", required=True)
    parser.add_argument("--local", nargs=2, metavar=("VERSION", "DIR"))
    parser.add_argument("--offer-usb", action="store_true", default=OFFER_USB)
    args = parser.parse_args()
    out = pathlib.Path(args.output)
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(ROOT / "site", out)
    shutil.copytree(args.flasher, out / "esp-web-tools")
    site_pages.build(ROOT, out)
    # "radio": newest radio firmware that can be installed from this page. Home Assistant reads it.
    versions = {"stable": None, "beta": None, "boards": {"stable": None, "beta": None},
                "radio": {"stable": None, "beta": None}}

    def add(channel, version, assets, notes):
        boards, radio = add_channel(out, channel, version, assets, notes, args.offer_usb)
        versions[channel] = version
        versions["boards"][channel] = boards
        versions["radio"][channel] = version if radio else None

    if args.local:
        version, folder = args.local
        add("beta", version, pathlib.Path(folder), "Local test build")
    else:
        published = releases()
        newest = {"beta": published[0] if published else None,
                  "stable": next((r for r in published if not r["isPrerelease"]), None)}
        for channel, release in newest.items():
            if not release:
                continue
            tag = release["tagName"]
            version = tag.removeprefix("v")
            with tempfile.TemporaryDirectory() as folder:
                subprocess.run(["gh", "release", "download", tag, "--dir", folder], check=True)
                add(channel, version, pathlib.Path(folder), summary(tag))
    (out / "versions.json").write_text(json.dumps(versions) + "\n")
    print(f"Site built in {out}: stable {versions['stable']}, beta {versions['beta']}")


if __name__ == "__main__":
    main()
