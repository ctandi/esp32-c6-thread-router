#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Builds the radio firmware of USB mode in Espressif's image plus two USB fixes
# (firmware-usb/patches). It is only ever installed over USB, so it is not signed.
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
image="etr-idf-radio"

# Stops here if a patch no longer fits the pinned ESP-IDF.
docker build -q -t "$image" "$repo/firmware-usb" > /dev/null
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e ROUTER_VERSION="${ROUTER_VERSION:-}" \
  --tmpfs /opt/esp/root_managed_components:mode=1777 \
  -v "$repo:/project" -w /project/firmware-usb "$image" idf.py build
ls -l "$repo/firmware-usb/build/esp-thread-radio.bin"
