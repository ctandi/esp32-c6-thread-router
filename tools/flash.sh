#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Writes a local build to a board over USB. Needs esptool on the PC.
# Usage: tools/flash.sh [--erase] [PORT]
set -euo pipefail

build="$(cd "$(dirname "$0")/.." && pwd)/firmware/build"
erase=0
if [[ "${1:-}" == "--erase" ]]; then erase=1; shift; fi
port="${1:-/dev/ttyACM0}"
esptool="$(command -v esptool || command -v esptool.py)"

if [[ $erase == 1 ]]; then
  "$esptool" --chip esp32c6 -p "$port" erase_flash
fi
"$esptool" --chip esp32c6 -p "$port" -b 460800 write_flash --flash_size 4MB \
  0x0 "$build/bootloader/bootloader.bin" \
  0x8000 "$build/partition_table/partition-table.bin" \
  0x9000 "$build/ota_data_initial.bin" \
  0x10000 "$build/esp-thread-router-signed.bin"
