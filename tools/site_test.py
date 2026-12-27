#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Opens the web installer with a simulated board and checks what it offers.

  tools/site_test.py --flasher DIR [--screenshots DIR]

--flasher is the dist/web folder of the esp-web-tools package. Nothing is written to a real board.
"""

import argparse
import functools
import http.server
import pathlib
import subprocess
import sys
import tempfile
import threading

from playwright.sync_api import expect, sync_playwright

import build_site

ROOT = pathlib.Path(__file__).resolve().parent.parent
VERSION = "0.2.0"
# A serial port that answers the installer's questions like a router, or stays silent.
FAKE_PORT = """
(version) => {
  const frame = (type, data) => {
    const body = [0x49, 0x4d, 0x50, 0x52, 0x4f, 0x56, 1, type, data.length, ...data];
    return new Uint8Array([...body, body.reduce((a, b) => a + b, 0) & 0xff, 10]);
  };
  const strings = (command, list) => {
    const data = list.flatMap((s) => [s.length, ...new TextEncoder().encode(s)]);
    return frame(4, [command, data.length, ...data]);
  };
  class Port extends EventTarget {
    async open() {
      let out;
      this.readable = new ReadableStream({ start: (c) => { out = c; } });
      this.writable = new WritableStream({ write: (bytes) => {
        if (!version || bytes[7] !== 3) return;
        if (bytes[9] === 2) out.enqueue(frame(1, [2]));
        if (bytes[9] === 3) out.enqueue(strings(3, ['ESP Thread Router', version, 'ESP32-C6', 'Test']));
      } });
    }
    async close() {}
    async setSignals() {}
    getInfo() { return {}; }
  }
  Object.defineProperty(navigator, 'serial', { value: { requestPort: async () => new Port() } });
}
"""


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def check(browser, url, label, version, screenshots):
    page = browser.new_page(viewport={"width": 900, "height": 900})
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.add_init_script(f"({FAKE_PORT})({'null' if version is None else repr(version)})")
    page.goto(url)
    page.get_by_role("button", name="Install").click()
    dialog = page.locator("ewt-install-dialog")
    entry = dialog.get_by_text("Install ESP Thread Router", exact=True)
    expect(entry).to_be_visible(timeout=15000)
    expect(dialog.get_by_text("Erase User Data")).to_have_count(0)
    entry.click()
    box = dialog.locator("ew-checkbox")
    expect(box).to_be_visible()
    if screenshots:
        page.screenshot(path=pathlib.Path(screenshots) / f"installer-{label}.png")
    erased = dialog.get_by_text("All data on the device will be erased.")
    dialog.get_by_text("Next", exact=True).click()
    expect(dialog.get_by_text("Confirm Installation")).to_be_visible()
    expect(erased).to_have_count(0)
    dialog.get_by_text("Back", exact=True).click()
    entry.click()
    box.click()
    dialog.get_by_text("Next", exact=True).click()
    expect(erased).to_be_visible()
    if errors:
        raise SystemExit(f"{label}: script errors: {errors}")
    page.close()
    print(f"PASS {label}: installing is offered, erasing can be chosen or left out")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--flasher", required=True)
    parser.add_argument("--screenshots")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        files, site = pathlib.Path(work) / "files", pathlib.Path(work) / "site"
        files.mkdir()
        for name in [name for name, _ in build_site.PARTS] + [build_site.app_name(VERSION)]:
            (files / name).write_bytes(b"test")
        subprocess.run([sys.executable, ROOT / "tools/build_site.py", site, "--flasher", args.flasher,
                        "--local", VERSION, files], check=True, stdout=subprocess.DEVNULL)
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=site))
        threading.Thread(target=server.serve_forever, daemon=True).start()
        with sync_playwright() as p:
            browser = p.chromium.launch()
            url = f"http://127.0.0.1:{server.server_address[1]}/"
            check(browser, url, "same-version", VERSION, args.screenshots)
            check(browser, url, "older-version", "0.1.0", args.screenshots)
            check(browser, url, "other-firmware", None, args.screenshots)
            browser.close()
        server.shutdown()


if __name__ == "__main__":
    main()
