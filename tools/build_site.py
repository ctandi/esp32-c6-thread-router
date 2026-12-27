#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Puts together the GitHub Pages site: the web flasher, the guides and the update lists.

  tools/build_site.py OUTPUT --flasher DIR          # releases from GitHub
  tools/build_site.py OUTPUT --flasher DIR --local VERSION DIR   # one set of local files, for tests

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


def app_name(version):
    return f"esp-thread-router-{version}.bin"


def write_manifest(folder, version, prefix, board_part):
    parts = [{"path": prefix + name, "offset": offset} for name, offset in PARTS]
    if board_part:
        parts.append(board_part)
    parts.append({"path": prefix + app_name(version), "offset": APP_OFFSET})
    manifest = {
        "name": "ESP Thread Router",  # must match what the firmware answers over USB
        "version": version,
        "new_install_prompt_erase": True,
        "builds": [{"chipFamily": "ESP32-C6", "parts": parts}],
    }
    folder.mkdir(exist_ok=True)
    (folder / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


def add_channel(out, channel, version, assets, notes):
    """Returns the boards to choose from, or None for a release from before there was a choice."""
    flash = out / "flash" / channel
    flash.mkdir(parents=True)
    for name, _ in PARTS:
        shutil.copy(assets / name, flash / name)
    app = (assets / app_name(version)).read_bytes()
    (flash / app_name(version)).write_bytes(app)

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
            write_manifest(folder, version, "../", {"path": "board.bin", "offset": generate_boards.FILE_OFFSET})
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
    return boards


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
    args = parser.parse_args()
    out = pathlib.Path(args.output)
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(ROOT / "site", out)
    shutil.copytree(args.flasher, out / "esp-web-tools")
    site_pages.build(ROOT, out)
    versions = {"stable": None, "beta": None, "boards": {"stable": None, "beta": None}}

    if args.local:
        version, folder = args.local
        versions["boards"]["beta"] = add_channel(out, "beta", version, pathlib.Path(folder), "Local test build")
        versions["beta"] = version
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
                versions["boards"][channel] = add_channel(out, channel, version, pathlib.Path(folder), summary(tag))
            versions[channel] = version
    (out / "versions.json").write_text(json.dumps(versions) + "\n")
    print(f"Site built in {out}: stable {versions['stable']}, beta {versions['beta']}")


if __name__ == "__main__":
    main()
