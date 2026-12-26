#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Builds and runs the tests that need no board. Each test_NAME.c names the
# source files it needs in a line "// sources: a.c b.c" (relative to firmware/).
set -euo pipefail

cd "$(dirname "$0")/.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

includes=()
for dir in components/*/include; do includes+=("-I$dir"); done

for test in test/test_*.c; do
  read -r -a sources < <(sed -n 's|^// sources: ||p' "$test")
  name="$(basename "$test" .c)"
  "${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
    "${includes[@]}" -Itest "$test" "${sources[@]}" -o "$out/$name"
  "$out/$name"
done
