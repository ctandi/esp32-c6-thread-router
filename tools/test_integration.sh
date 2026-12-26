#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Unit tests of the Home Assistant integration, in a clean Python container.
set -eu
cd "$(dirname "$0")/.."
exec docker run --rm -v "$PWD:/repo:ro" -v etr-pip:/root/.cache/pip -w /repo -e PYTHONDONTWRITEBYTECODE=1 python:3.14 sh -c \
  'pip install -q --root-user-action=ignore pytest-homeassistant-custom-component==0.13.375 habluetooth==7.1.2 && pytest -q -p no:cacheprovider'
