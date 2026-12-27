#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Writes a local build to a board over USB. Needs esptool on the PC.
# Usage: tools/flash.sh [--erase] [--board ID] [PORT]
# --board writes down which board this is, like the web installer does. IDs: shared/boards.yaml
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/firmware/build"
erase=0
board=""
if [[ "${1:-}" == "--erase" ]]; then erase=1; shift; fi
if [[ "${1:-}" == "--board" ]]; then board="${2:?--board needs an ID}"; shift 2; fi
port="${1:-/dev/ttyACM0}"
esptool="$(command -v esptool || command -v esptool.py)"

if [[ $erase == 1 ]]; then
  "$esptool" --chip esp32c6 -p "$port" erase_flash
fi
extra=()
if [[ -n "$board" ]]; then
  file="$(mktemp)"
  trap 'rm -f "$file"' EXIT
  python3 "$root/tools/generate_boards.py" --board-file "$board" "$file"
  extra=(0xF000 "$file")
fi
"$esptool" --chip esp32c6 -p "$port" -b 460800 write_flash --flash_size 4MB \
  0x0 "$build/bootloader/bootloader.bin" \
  0x8000 "$build/partition_table/partition-table.bin" \
  0x9000 "$build/ota_data_initial.bin" \
  0x10000 "$build/esp-thread-router-signed.bin" \
  "${extra[@]}"
