#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Fails if the firmware is getting too big for its slot (docs/PLAN.md, section 5)."""

import os
import sys

SLOT = 0x1F0000
WARN = 1_850_000
FAIL = 1_930_000


def main():
    build = os.path.join(os.path.dirname(__file__), "..", "firmware", "build")
    signed = os.path.join(build, "esp-thread-router-signed.bin")
    plain = os.path.join(build, "esp-thread-router.bin")
    if os.path.exists(signed):
        size = os.path.getsize(signed)
    else:
        # Signing adds one 4 KB block after padding to 4 KB.
        size = -(-os.path.getsize(plain) // 4096) * 4096 + 4096
    print(f"Firmware: {size:,} bytes, {size / SLOT:.0%} of the slot, limit {FAIL:,}")
    if size > FAIL:
        print("::error::The firmware is over the size limit")
        return 1
    if size > WARN:
        print("::warning::The firmware is close to the size limit")
    return 0


if __name__ == "__main__":
    sys.exit(main())
