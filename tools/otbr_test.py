#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Runs python-otbr-api, the library Home Assistant uses, against a router.

  pip install python-otbr-api==3.3.0
  tools/otbr_test.py                  # against the pretend router
  tools/otbr_test.py --url http://... # against a real one

On a real router this removes and restores its Thread network. Use it only on
a test board. Keys are never printed.
"""

import argparse
import asyncio
import sys
import warnings

import aiohttp
import python_otbr_api
from python_otbr_api import OTBR, tlv_parser

import dev_secrets
import mock_device
from router_client import Router

failures = []


def check(name, condition, detail=""):
    print(("PASS " if condition else "FAIL ") + name + (f"  ({detail})" if detail else ""))
    if not condition:
        failures.append(name)


async def refused(call, error):
    try:
        await call
    except error:
        return True
    return False


async def run(url):
    async with aiohttp.ClientSession() as session:
        router = OTBR(url, session)
        check("border agent ID", len(await router.get_border_agent_id()) == 16)
        check("extended address", len(await router.get_extended_address()) == 8)

        original = await router.get_active_dataset_tlvs()
        check("active dataset as TLVs", bool(original))
        fields = await router.get_active_dataset()
        check("active dataset as fields", bool(fields) and 11 <= fields.channel <= 26
              and bool(fields.network_key) and bool(fields.extended_pan_id))
        check("a new network is refused while Thread runs",
              await refused(router.set_active_dataset_tlvs(original), python_otbr_api.ThreadNetworkActiveError))

        check("no pending dataset", await router.get_pending_dataset_tlvs() is None)
        pending = tlv_parser.pending_dataset(tlv_parser.parse_tlv(original.hex()), 300000)
        await router.set_pending_dataset_tlvs(bytes.fromhex(tlv_parser.encode_tlv(pending)))
        stored = None
        for _ in range(10):
            stored = await router.get_pending_dataset_tlvs()
            if stored:
                break
            await asyncio.sleep(1)
        check("a pending dataset is stored", bool(stored))
        check("a second pending dataset is refused", await refused(
            router.set_pending_dataset_tlvs(original), python_otbr_api.PendingDatasetConflictError))
        await router.delete_pending_dataset()
        check("the pending dataset is removed", await router.get_pending_dataset_tlvs() is None)

        await router.set_enabled(False)
        await router.delete_active_dataset()
        check("the active dataset can be removed", await router.get_active_dataset_tlvs() is None)
        await router.set_active_dataset_tlvs(original)
        check("a dataset can be set", await router.get_active_dataset_tlvs() == original)

        await router.factory_reset()
        check("factory reset removes the network", await router.get_active_dataset_tlvs() is None)
        await router.set_active_dataset_tlvs(original)
        await router.set_enabled(True)
        restored = await router.get_active_dataset()
        check("the network is restored", bool(restored) and restored.extended_pan_id == fields.extended_pan_id)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--url")
    args = parser.parse_args()
    server = None
    if args.url:
        url, password = args.url, dev_secrets.get("router_password")
    else:
        password = "test-password"
        server, _ = mock_device.serve(port=0, password=password)
        url = f"http://127.0.0.1:{server.server_address[1]}"

    owner = Router(url)
    owner.log_in(password)
    status, created, _ = owner.api("POST", "tokens", {"name": "otbr"})
    check("the router hands out an address for Home Assistant", status == 200 and "@" in created["url"])
    warnings.simplefilter("ignore", DeprecationWarning)
    try:
        asyncio.run(run(created["url"]))
    finally:
        owner.api("DELETE", "tokens/otbr")
        if server:
            server.shutdown()
    print(f"{len(failures)} failed" if failures else "All passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
