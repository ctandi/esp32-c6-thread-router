#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Unit tests of the Home Assistant integration, in a clean Python container.
set -eu
cd "$(dirname "$0")/.."
exec docker run --rm -v "$PWD:/repo:ro" -v etr-pip:/root/.cache/pip -w /repo -e PYTHONDONTWRITEBYTECODE=1 python:3.14 sh -c \
  'pip install -q --root-user-action=ignore pytest-homeassistant-custom-component==0.13.375 habluetooth==7.1.2
   # What the Home Assistant parts we use for USB mode need: their own lists say which versions.
   pip install -q --root-user-action=ignore $(python -c "
import json, pathlib, homeassistant.components as c
for name in (\"usb\", \"hassio\"):
    print(*json.loads((pathlib.Path(c.__path__[0]) / name / \"manifest.json\").read_text()).get(\"requirements\", []))
")
   pytest -q -p no:cacheprovider'
