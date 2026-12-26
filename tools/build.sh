#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Builds the firmware in Espressif's official Docker image and signs it.
# Usage: tools/build.sh [--no-sign]
set -euo pipefail

repo="$(cd "$(dirname "$0")/.." && pwd)"
image="espressif/idf:v5.5.7"
key="${SIGNING_KEY_FILE:-$HOME/.config/esp-thread-router/signing-key.pem}"

run() {
  docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e ROUTER_VERSION="${ROUTER_VERSION:-}" \
    --tmpfs /opt/esp/root_managed_components:mode=1777 \
    -v "$repo:/project" -w /project/firmware "$@"
}

run "$image" idf.py ${IDF_EXTRA_ARGS:-} build

if [[ "${1:-}" == "--no-sign" ]]; then
  exit 0
fi

# Updates are only accepted when signed with this key. Keep a copy somewhere safe.
if [[ ! -f "$key" ]]; then
  echo "No signing key yet, creating $key"
  mkdir -p "$(dirname "$key")"
  chmod 700 "$(dirname "$key")"
  run -v "$(dirname "$key"):/keys" "$image" \
    espsecure.py generate_signing_key --version 2 --scheme rsa3072 "/keys/$(basename "$key")"
  chmod 600 "$key"
fi
run -v "$key:/keys/signing-key.pem:ro" "$image" \
  espsecure.py sign_data --version 2 --keyfile /keys/signing-key.pem \
  --output build/esp-thread-router-signed.bin build/esp-thread-router.bin
ls -l "$repo/firmware/build/esp-thread-router-signed.bin"
