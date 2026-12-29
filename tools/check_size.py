#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Fails if a firmware is getting too big for its slot (docs/PLAN.md, section 5)."""

import os
import sys

SLOT = 0x1F0000
WARN = 1_850_000
FAIL = 1_930_000
# The radio firmware of USB mode only drives the radio. Much more means something crept in.
RADIO_FAIL = 500_000


def radio():
    path = os.path.join(os.path.dirname(__file__), "..", "firmware-usb", "build", "esp-thread-radio.bin")
    size = os.path.getsize(path)
    print(f"Radio firmware: {size:,} bytes, limit {RADIO_FAIL:,}")
    if size > RADIO_FAIL:
        print("::error::The radio firmware is over the size limit")
        return 1
    return 0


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
    return radio()


if __name__ == "__main__":
    sys.exit(main())
