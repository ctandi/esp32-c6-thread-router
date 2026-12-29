#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Creates everything that depends on the board list, shared/boards.yaml.

  tools/generate_boards.py                    write the files
  tools/generate_boards.py --check            fail if a file is out of date
  tools/generate_boards.py --release-list F   write the list attached to a release
  tools/generate_boards.py --board-file ID F  write the file that names one board
"""

import json
import pathlib
import re
import struct
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
NOTE = "Generated from shared/boards.yaml by tools/generate_boards.py. Do not edit."
REPO = "https://github.com/ctandi/esp32-c6-thread-router"
REPORT_URL = f"{REPO}/issues/new?template=board_report.yml"

# Where the installer writes the chosen board, in the free space below the firmware.
FILE_OFFSET = 0xF000
FILE_MAGIC = b"ETRB"
FILE_VERSION = 1
FILE_SIZE = 12

# Pins that must never be driven: BOOT button, USB and the pins of the built-in flash.
FORBIDDEN_PINS = {9, 12, 13, 24, 25, 26, 27, 28, 29, 30}

GENERIC = "generic_esp32c6"


def load():
    import yaml  # not needed by build_site.py, which only uses board_file()

    data = yaml.safe_load((ROOT / "shared/boards.yaml").read_text(encoding="utf-8"))
    validate(data["boards"])
    return data["boards"], data.get("left_out") or []


def pins(board):
    light = board.get("light") or {}
    antenna = board.get("antenna") or {}
    power = light.get("power") or {}
    values = [light.get("pin"), power.get("pin"), antenna.get("enable_pin"), antenna.get("select_pin")]
    return [p for p in values if p is not None]


def validate(boards):
    ids = [b["id"] for b in boards]
    if len(set(ids)) != len(ids):
        raise SystemExit("Duplicate board id in shared/boards.yaml")
    if [b["number"] for b in boards] != list(range(len(boards))):
        raise SystemExit("Board numbers must be 0, 1, 2, ... in order: append new boards at the end")
    if ids[:2] != ["xiao_esp32c6", GENERIC]:
        raise SystemExit("Numbers 0 and 1 belong to the XIAO and to the unknown board")
    for board in boards:
        name = board["id"]
        if not re.fullmatch(r"[a-z0-9_]{1,31}", name):
            raise SystemExit(f"{name}: an id may only hold a-z, 0-9 and _")
        if board["status"] not in ("tested", "experimental"):
            raise SystemExit(f"{name}: unknown status")
        if board["flash_mb"] < 4:
            raise SystemExit(f"{name}: needs at least 4 MB of flash")
        used = pins(board)
        if len(set(used)) != len(used):
            raise SystemExit(f"{name}: a pin is listed twice")
        bad = [p for p in used if p in FORBIDDEN_PINS or not 0 <= p <= 30]
        if bad:
            raise SystemExit(f"{name}: these pins must not be driven: {bad}")
        light = board.get("light")
        if light and light["kind"] not in ("plain", "rgb"):
            raise SystemExit(f"{name}: unknown kind of light")
        if name != GENERIC and not board.get("sources"):
            raise SystemExit(f"{name}: needs sources")


def board_file(number):
    """The small file that tells the firmware which board it is on."""
    head = FILE_MAGIC + struct.pack("<BBH", FILE_VERSION, number, 0)
    return head + struct.pack("<I", zlib.crc32(head))


def ordered(boards):
    """Tested boards first, then experimental ones by name, the unknown board last."""
    return sorted(boards, key=lambda b: (b["id"] == GENERIC, b["status"] != "tested", b["name"].lower()))


def release_list(boards):
    return [{"id": b["id"], "number": b["number"], "name": b.get("installer_name", b["name"]),
             "status": b["status"], "note": b.get("note", "")} for b in ordered(boards)]


def firmware(boards):
    kinds = {"plain": "LIGHT_PLAIN", "rgb": "LIGHT_RGB"}
    lines = ["// SPDX-License-Identifier: MPL-2.0", f"// {NOTE}", "#pragma once", "",
             "// Included by board_logic.c only, after board_logic.h.", "", "static const board_info_t BOARD_TABLE[] = {"]
    for b in boards:
        light = b.get("light") or {}
        power = light.get("power") or {}
        antenna = b.get("antenna") or {}
        values = [json.dumps(b["id"]), kinds.get(light.get("kind"), "LIGHT_NONE"), light.get("pin", -1),
                  light.get("lit_level", 1), power.get("pin", -1), power.get("level", 1),
                  antenna.get("enable_pin", -1), antenna.get("enable_level", 0), antenna.get("select_pin", -1),
                  antenna.get("external_level", 1)]
        lines.append("    {" + ", ".join(map(str, values)) + "},")
    lines.append("};")
    return "\n".join(lines) + "\n"


def test_files(boards):
    lines = ["// SPDX-License-Identifier: MPL-2.0", f"// {NOTE}", "#pragma once", "",
             "// The board files as the installer writes them, to check that the firmware reads them.",
             f"static const uint8_t BOARD_FILES[][{FILE_SIZE}] = {{"]
    for b in boards:
        data = ", ".join(f"0x{byte:02x}" for byte in board_file(b["number"]))
        lines.append(f"    {{{data}}},  // {b['id']}")
    lines.append("};")
    return "\n".join(lines) + "\n"


def web(boards):
    rows = [{"id": b["id"], "name": b["name"], "antenna": bool(b.get("antenna")),
             "experimental": b["status"] != "tested" and b["id"] != GENERIC} for b in ordered(boards)]
    body = ",\n".join("  " + json.dumps(row, ensure_ascii=False) for row in rows)
    return f"// SPDX-License-Identifier: MPL-2.0\n// {NOTE}\nconst BOARDS = [\n{body}\n];\n"


def light_text(board):
    light = board.get("light")
    if not light:
        return "not used"
    return "one colour" if light["kind"] == "plain" else "colour LED, shown in white"


def status_text(board):
    return "Tested" if board["status"] == "tested" else "Experimental"


def table(boards):
    lines = ["| Board | Status | Status light |", "|---|---|---|"]
    for b in ordered(boards):
        name = f"[{b['name']}]({b['page']})" if b.get("page") else b["name"]
        lines.append(f"| {name} | {status_text(b)} | {light_text(b)} |")
    return "\n".join(lines) + "\n"


def documentation(boards, left_out):
    lines = ["# Boards", "", f"<!-- {NOTE} -->", "",
             "Every board here has an ESP32-C6 chip and at least 4 MB of memory. All of them get the same",
             "firmware. The web installer additionally writes down which board you picked, so that the",
             "router uses the right pins for its light.", "",
             "The same boards are meant to work [plugged into Home Assistant over USB](manual.md#plugged-into-home-assistant-over-usb),",
             "which is in preparation. That needs a USB socket connected to the chip itself, not only to a serial adapter.", "",
             "**Tested** means this firmware has run on that board. **Experimental** means the pins were",
             "taken from the maker's documents, but nobody has reported a test yet.", "",
             f"**Tried one? [Please tell us how it went]({REPORT_URL})**, also if everything just works.", "",
             table(boards),
             "The BOOT button works the same on all of them. Boards with a separate antenna socket use",
             "their built-in antenna, except the XIAO, where you can choose in the settings.", "",
             "## Where the pin information comes from", ""]
    for b in ordered(boards):
        if not b.get("sources"):
            continue
        lines.append(f"### {b['name']}")
        lines.append("")
        if b.get("note"):
            lines += [b["note"], ""]
        lines += [f"- <{url}>" for url in b["sources"]]
        lines.append("")
    if left_out:
        lines += ["## Boards that are not listed, and why", "",
                  "You can still try one as **Other or unknown board**: the router then drives no pins.",
                  "That needs at least 4 MB of memory and a USB socket connected to the chip or to a",
                  "serial adapter on the board.", "",
                  "| Board | Why it is not listed |", "|---|---|"]
        lines += [f"| {b['name']} | {b['reason']} |" for b in left_out]
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def report_form(boards):
    options = [b["name"] for b in ordered(boards) if b["id"] != GENERIC] + ["Another board (please name it below)"]
    intro = ('Every report helps, also a short "it just works". '
             "Please do not post passwords, network names or keys.")
    lines = [f"# {NOTE}", "name: Board report", "description: Tell us whether the firmware works on your board",
             "labels: [board report]", "body:",
             "  - type: markdown", "    attributes:", f"      value: {json.dumps(intro)}",
             "  - type: dropdown", "    id: board", "    attributes:", "      label: Board",
             "      options:"]
    lines += [f"        - {json.dumps(name)}" for name in options]
    lines += ["    validations:", "      required: true",
              "  - type: input", "    id: other", "    attributes:", "      label: Name and shop page, for another board",
              "  - type: dropdown", "    id: mode", "    attributes:", "      label: How do you use it?", "      options:",
              "        - Standalone over Wi-Fi", "        - Plugged into Home Assistant over USB",
              "    validations:", "      required: true",
              "  - type: input", "    id: version", "    attributes:", "      label: Firmware version",
              "      placeholder: shown on the Overview page or the Thread radio page", "    validations:", "      required: true",
              "  - type: dropdown", "    id: result", "    attributes:", "      label: Result", "      options:",
              "        - Everything works", "        - Works with problems", "        - Does not work",
              "    validations:", "      required: true"]
    for key, label, hint in (("light", "Status light", "Does it blink? In which colour?"),
                             ("button", "BOOT button", "Holding it for 5 seconds opens the setup hotspot."),
                             ("signal", "Wi-Fi signal", "From the Diagnostics page, for example -62 dBm"),
                             ("time", "Running for", "for example 3 days")):
        lines += ["  - type: input", f"    id: {key}", "    attributes:", f"      label: {label}",
                  f"      description: {json.dumps(hint)}"]
    lines += ["  - type: textarea", "    id: notes", "    attributes:", "      label: Anything else"]
    return "\n".join(lines) + "\n"


def readme(boards):
    text = (ROOT / "README.md").read_text(encoding="utf-8")
    start, end = "<!-- boards:start -->", "<!-- boards:end -->"
    if start not in text or end not in text:
        raise SystemExit("README.md has no board table markers")
    head, rest = text.split(start, 1)
    tail = rest.split(end, 1)[1]
    return f"{head}{start}\n{table(boards)}{end}{tail}"


def main():
    boards, left_out = load()
    if len(sys.argv) > 1 and sys.argv[1] == "--release-list":
        pathlib.Path(sys.argv[2]).write_text(json.dumps(release_list(boards), indent=1) + "\n", encoding="utf-8")
        return 0
    if len(sys.argv) > 1 and sys.argv[1] == "--board-file":
        numbers = {b["id"]: b["number"] for b in boards}
        if sys.argv[2] not in numbers:
            raise SystemExit("Unknown board. One of: " + ", ".join(numbers))
        pathlib.Path(sys.argv[3]).write_bytes(board_file(numbers[sys.argv[2]]))
        return 0
    outputs = {
        "firmware/components/board/include/boards_gen.h": firmware(boards),
        "firmware/test/board_files_gen.h": test_files(boards),
        "web/boards.js": web(boards),
        "docs/boards.md": documentation(boards, left_out),
        ".github/ISSUE_TEMPLATE/board_report.yml": report_form(boards),
        "README.md": readme(boards),
    }
    stale = []
    for name, text in outputs.items():
        path = ROOT / name
        if path.exists() and path.read_text(encoding="utf-8") == text:
            continue
        stale.append(name)
        if "--check" not in sys.argv:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
    if "--check" in sys.argv and stale:
        print("Out of date, run tools/generate_boards.py: " + ", ".join(stale))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
