#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Stores the Wi-Fi login for the development board outside the repository.
# Nothing is shown on screen, sent anywhere or written to a log.
set -euo pipefail
umask 077

dir="${XDG_CONFIG_HOME:-$HOME/.config}/esp-thread-router"
file="$dir/dev.json"

read -r -p "Wi-Fi name (2.4 GHz): " ssid
read -r -s -p "Wi-Fi password (stays invisible): " password
echo

if [ -z "$ssid" ] || [ "$(printf %s "$ssid" | wc -c)" -gt 32 ]; then
  echo "The Wi-Fi name must have 1 to 32 characters. Nothing was saved." >&2
  exit 1
fi
if [ "${#password}" -lt 8 ] || [ "${#password}" -gt 63 ]; then
  echo "The password must have 8 to 63 characters. Nothing was saved." >&2
  exit 1
fi

mkdir -p "$dir"
chmod 700 "$dir"
printf '%s\0%s' "$ssid" "$password" | python3 -c '
import json, sys
ssid, password = sys.stdin.buffer.read().decode().split("\0")
json.dump({"wifi_ssid": ssid, "wifi_password": password}, open(sys.argv[1], "w"))
' "$file"
chmod 600 "$file"
echo "Saved. Only your user account can read it: $file"
