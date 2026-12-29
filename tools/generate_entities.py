#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Creates the entity tables from shared/entities.yaml.

  tools/generate_entities.py          write the files
  tools/generate_entities.py --check  fail if a file is out of date
"""

import json
import pathlib
import sys

import yaml

ROOT = pathlib.Path(__file__).resolve().parent.parent
NOTE = "Generated from shared/entities.yaml by tools/generate_entities.py. Do not edit."


def c_string(value):
    return json.dumps(value or "", ensure_ascii=False)


def modes(e):
    return e.get("modes", ["wifi"])


def firmware(entities):
    entities = [e for e in entities if "wifi" in modes(e)]
    lines = ["// SPDX-License-Identifier: MPL-2.0", f"// {NOTE}", "#pragma once", "",
             "// X(id, key, name, is_text, unit, device_class, state_class, main, off_by_default)",
             "#define ENTITY_LIST(X) \\"]
    for e in entities:
        fields = [e["key"], c_string(e["key"]), c_string(e["name"]), int(e["kind"] == "text"),
                  c_string(e.get("unit")), c_string(e.get("class")), c_string(e.get("state")),
                  int(e.get("main", False)), int(e.get("off", False))]
        lines.append(f"    X({', '.join(map(str, fields))}) \\")
    lines[-1] = lines[-1][:-2]
    return "\n".join(lines) + "\n"


def integration(entities):
    lines = [f'"""{NOTE}"""', "", "# key, name, is_text, unit, device_class, state_class, main, off_by_default, modes",
             "ENTITIES = ("]
    for e in entities:
        row = (e["key"], e["name"], e["kind"] == "text", e.get("unit"), e.get("class"), e.get("state"),
               e.get("main", False), e.get("off", False), tuple(modes(e)))
        lines.append(f"    {row!r},")
    lines.append(")")
    return "\n".join(lines) + "\n"


def web(entities):
    rows = [{"key": e["key"], "name": e["name"], "unit": e.get("unit", ""), "modes": modes(e), "help": e["help"]}
            for e in entities]
    body = ",\n".join("  " + json.dumps(row, ensure_ascii=False) for row in rows)
    return f"// SPDX-License-Identifier: MPL-2.0\n// {NOTE}\nconst ENTITIES = [\n{body}\n];\n"


def documentation(entities):
    lines = ["# Values the router reports", "", f"<!-- {NOTE} -->", "",
             "The web interface, the local API, MQTT and the Home Assistant integration all show these values.",
             "Percentages are measured over the last five minutes.", "",
             "**Mode:** where the value exists. Wi-Fi is the standalone router; USB is the board as a radio with",
             "Home Assistant's OpenThread Border Router app, where only the integration shows values.", "",
             "| Name | Key | Unit | Mode | Meaning |", "|---|---|---|---|---|"]
    for e in entities:
        where = " and ".join({"wifi": "Wi-Fi", "usb": "USB"}[m] for m in modes(e))
        lines.append(f"| {e['name']} | `{e['key']}` | {e.get('unit', '')} | {where} | {e['help']} |")
    return "\n".join(lines) + "\n"


def main():
    entities = yaml.safe_load((ROOT / "shared/entities.yaml").read_text(encoding="utf-8"))
    keys = [e["key"] for e in entities]
    if len(set(keys)) != len(keys):
        print("Duplicate key in shared/entities.yaml")
        return 1
    outputs = {
        "firmware/components/diagnostics/include/entities_gen.h": firmware(entities),
        "custom_components/esp_thread_router/entities.py": integration(entities),
        "web/entities.js": web(entities),
        "docs/entities.md": documentation(entities),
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
        print("Out of date, run tools/generate_entities.py: " + ", ".join(stale))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
