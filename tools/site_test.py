#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Opens the web installer with a simulated board and checks what it offers.

  tools/site_test.py --flasher DIR [--screenshots DIR]

--flasher is the dist/web folder of the esp-web-tools package. Nothing is written to a real board.
Needs the playwright, pyyaml and markdown packages.
"""

import argparse
import functools
import http.server
import json
import pathlib
import subprocess
import sys
import tempfile
import threading
import urllib.parse

from playwright.sync_api import expect, sync_playwright

import build_site
import generate_boards
import indexnow
import site_pages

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


def check(browser, url, label, version, screenshots, board=None):
    page = browser.new_page(viewport={"width": 900, "height": 900})
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.add_init_script(f"({FAKE_PORT})({'null' if version is None else repr(version)})")
    page.goto(url)
    install = page.get_by_role("button", name="Install")
    if board:
        choose_board(page, board)
    else:
        expect(page.locator("#board-row")).to_be_hidden()
    install.click()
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


def choose_board(page, board):
    install = page.get_by_role("button", name="Install")
    expect(page.locator("#board")).to_be_visible()
    expect(install).to_be_hidden()  # nothing is preselected
    page.select_option("#board", board)


def check_boards(browser, url, boards):
    """Every board must load its own manifest, whose files exist, with its own board file."""
    page = browser.new_page()
    page.add_init_script(f"({FAKE_PORT})(null)")
    page.goto(url)
    install = page.get_by_role("button", name="Install")
    for board in generate_boards.release_list(boards):
        page.select_option("#board", board["id"])
        expect(install).to_be_visible()
        path = page.locator("#button").get_attribute("manifest")
        if path != f"flash/beta/{board['id']}/manifest.json":
            raise SystemExit(f"{board['id']}: wrong manifest {path}")
        base = url + path
        parts = page.request.get(base).json()["builds"][0]["parts"]
        if sorted(p["offset"] for p in parts) != [0x0, 0x8000, 0x9000, 0xF000, 0x10000]:
            raise SystemExit(f"{board['id']}: wrong parts")
        for part in parts:
            response = page.request.get(urllib.parse.urljoin(base, part["path"]))
            if not response.ok:
                raise SystemExit(f"{board['id']}: missing {part['path']}")
            if part["offset"] == 0xF000 and response.body() != generate_boards.board_file(board["number"]):
                raise SystemExit(f"{board['id']}: wrong board file")
        experimental = board["status"] == "experimental" and board["id"] != "generic_esp32c6"
        expect(page.locator("#board-note a")).to_have_count(1 if experimental else 0)
    page.select_option("#board", "")
    expect(install).to_be_hidden()
    page.close()
    print(f"PASS boards: {len(boards)} boards each load their own files")


def check_pages(browser, url, site, screenshots):
    """What search engines and phones see of every page."""
    files = ["index.html"] + [page for _, page, *_ in site_pages.PAGES]
    addresses = [site_pages.BASE + ("" if f == "index.html" else f) for f in files]
    seen, links = {"title": set(), "description": set()}, []
    ids = {}
    for file, address in zip(files, addresses):
        page = browser.new_page(viewport={"width": 390, "height": 844})
        elsewhere = []
        page.on("request", lambda r: None if r.url.startswith(url) else elsewhere.append(r.url))
        page.goto(url + file, wait_until="networkidle")
        title = page.title()
        description = page.locator('meta[name="description"]').get_attribute("content")
        for kind, value in (("title", title), ("description", description)):
            if not value or value in seen[kind]:
                raise SystemExit(f"{file}: {kind} is missing or used twice")
            seen[kind].add(value)
        if page.locator("h1").count() != 1:
            raise SystemExit(f"{file}: needs exactly one main heading")
        if page.locator('link[rel="canonical"]').get_attribute("href") != address:
            raise SystemExit(f"{file}: wrong canonical address")
        if page.locator('meta[property="og:url"]').get_attribute("content") != address:
            raise SystemExit(f"{file}: wrong preview data")
        if page.evaluate("document.documentElement.scrollWidth > window.innerWidth"):
            raise SystemExit(f"{file}: scrolls sideways on a phone")
        if elsewhere:
            raise SystemExit(f"{file}: loads from other sites: {elsewhere}")
        ids[file] = set(page.eval_on_selector_all("[id]", "all => all.map(e => e.id)"))
        links += [(file, href) for href in page.eval_on_selector_all("a[href]", "all => all.map(e => e.getAttribute('href'))")]
        if screenshots:
            page.screenshot(path=pathlib.Path(screenshots) / f"page-{file.removesuffix('.html')}.png")
        page.close()
    repo = f"{site_pages.REPO}/blob/main/"
    for file, href in links:
        if href.startswith(repo):
            if not (ROOT / href.removeprefix(repo).partition("#")[0]).exists():
                raise SystemExit(f"{file}: link to a file that does not exist: {href}")
        elif not href.startswith("http"):
            target, _, anchor = href.partition("#")
            target = "index.html" if target == "./" else target or file
            if not (site / target).is_file() or (anchor and anchor not in ids.get(target, ())):
                raise SystemExit(f"{file}: broken link {href}")
    if indexnow.request_body(site)["urlList"] != addresses:
        raise SystemExit("the sitemap does not list exactly the pages")
    picture = (site / "preview.png").read_bytes()
    if (int.from_bytes(picture[16:20], "big"), int.from_bytes(picture[20:24], "big")) != (1280, 640):
        raise SystemExit("preview.png is not 1280 x 640")
    print(f"PASS pages: {len(files)} pages, {len(links)} links, sitemap")


def run(browser, work, flasher, screenshots, boards):
    """Builds the site from stand-in files, with or without a board list, and checks it."""
    label = "boards" if boards else "no-board-list"
    files, site = work / f"files-{label}", work / f"site-{label}"
    files.mkdir()
    for name in [name for name, _ in build_site.PARTS] + [build_site.app_name(VERSION)]:
        (files / name).write_bytes(b"test")
    if boards:
        (files / "boards.json").write_text(json.dumps(generate_boards.release_list(boards)))
    subprocess.run([sys.executable, ROOT / "tools/build_site.py", site, "--flasher", flasher,
                    "--local", VERSION, files], check=True, stdout=subprocess.DEVNULL)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=site))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{server.server_address[1]}/"
    board = "xiao_esp32c6" if boards else None
    check(browser, url, f"{label}, same version", VERSION, screenshots, board)
    check(browser, url, f"{label}, older version", "0.1.0", screenshots, board)
    check(browser, url, f"{label}, other firmware", None, screenshots, board)
    if boards:
        check_boards(browser, url, boards)
        check_pages(browser, url, site, screenshots)
    server.shutdown()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--flasher", required=True)
    parser.add_argument("--screenshots")
    args = parser.parse_args()
    boards, _ = generate_boards.load()
    with tempfile.TemporaryDirectory() as work, sync_playwright() as p:
        browser = p.chromium.launch()
        run(browser, pathlib.Path(work), args.flasher, args.screenshots, boards)
        run(browser, pathlib.Path(work), args.flasher, args.screenshots, None)
        browser.close()


if __name__ == "__main__":
    main()
