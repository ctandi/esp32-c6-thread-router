#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Clicks through the web interface against the mock device.

  pip install playwright==1.66.1 pyyaml && playwright install chromium
  tools/web_test.py [--screenshots DIR]

Fails on script errors, blocked content, and pages wider than a phone screen.
The pages are also checked inside the Home Assistant sidebar panel (USB mode), with
stand-in answers instead of Home Assistant.
"""

import argparse
import json
import pathlib
import sys

from playwright.sync_api import expect, sync_playwright

import mock_device

ROOT = pathlib.Path(__file__).resolve().parent.parent
INTEGRATION = ROOT / "custom_components" / "esp_thread_router"
HA = "http://homeassistant.test"
USB_PAGES = {
    "overview": "Radio", "devices": "Direct radio neighbours", "map": "Routers",
    "thread": "Status", "diagnostics": "All values",
}

PASSWORD = "test-password"
PAGES = {
    "overview": "Shared radio", "devices": "Direct radio neighbours", "map": "Routers",
    "thread": "Channel advisor", "diagnostics": "All values", "updates": "Install from a file",
    "settings": "Factory reset",
}
problems = []


def url_of(server):
    return f"http://127.0.0.1:{server.server_address[1]}/"


def watch(page, label):
    page.on("pageerror", lambda error: problems.append(f"{label}: script error: {error}"))
    page.on("console", lambda message: message.type == "error" and "401" not in message.text
            and problems.append(f"{label}: {message.text}"))


def no_sideways_scrolling(page, label):
    width = page.evaluate("document.documentElement.scrollWidth - window.innerWidth")
    if width > 0:
        problems.append(f"{label}: page is {width} px wider than the screen")


def first_run(browser):
    server, router = mock_device.serve(port=0, scenario="new")
    page = browser.new_page()
    watch(page, "first run")
    page.goto(url_of(server))
    expect(page.get_by_role("heading", name="Set an admin password")).to_be_visible()
    expect(page.get_by_text("one radio for Wi")).to_be_visible()
    page.get_by_label("New password").fill(PASSWORD)
    page.get_by_label("Repeat the password").fill("something-else")
    page.get_by_role("button", name="Save password").click()
    expect(page.get_by_role("alert")).to_contain_text("not the same")
    page.get_by_label("Repeat the password").fill(PASSWORD)
    page.get_by_role("button", name="Save password").click()
    expect(page.get_by_role("heading", name="Create a new network")).to_be_visible()
    page.get_by_role("button", name="Create network").click()
    expect(page.get_by_role("heading", name="Channel advisor")).to_be_visible()
    if not router.has_network:
        problems.append("first run: no network was created")
    page.close()
    server.shutdown()


def login_and_actions(browser):
    server, router = mock_device.serve(port=0, password=PASSWORD)
    page = browser.new_page()
    watch(page, "actions")
    page.goto(url_of(server))
    page.get_by_label("Admin password").fill("wrong-password")
    page.get_by_role("button", name="Log in").click()
    expect(page.get_by_role("alert")).to_contain_text("Wrong password")
    page.get_by_label("Admin password").fill(PASSWORD)
    page.get_by_role("button", name="Log in").click()
    expect(page.get_by_role("heading", name="Shared radio")).to_be_visible()
    page.get_by_role("button", name="What you can do").click()
    expect(page.get_by_text("Add a second border router")).to_be_visible()

    # A reload keeps the session.
    page.reload()
    expect(page.get_by_role("heading", name="Shared radio")).to_be_visible()

    page.goto(url_of(server) + "#/settings")
    # Only some boards have an antenna switch.
    antenna = page.get_by_label("Use the external antenna")
    expect(antenna).to_be_visible()
    page.select_option("#board", "waveshare_c6_zero")
    expect(antenna).to_be_hidden()
    page.select_option("#board", "xiao_esp32c6")
    expect(antenna).to_be_visible()
    page.get_by_label("Name of this router").fill("Hallway")
    page.get_by_role("button", name="Save").first.click()
    expect(page.get_by_role("status")).to_contain_text("Saved")
    if router.settings["name"] != "Hallway":
        problems.append("actions: the name was not saved")

    page.goto(url_of(server) + "#/thread")
    page.get_by_role("button", name="Create address").click()
    expect(page.locator(".secret")).to_contain_text("http://ha:")
    page.get_by_role("button", name="Show dataset").click()
    expect(page.locator(".secret")).to_have_count(2)
    page.get_by_role("button", name="Measure channels").click()
    expect(page.get_by_text("recommended")).to_be_visible()
    page.once("dialog", lambda dialog: dialog.accept())
    page.get_by_role("button", name="Move to channel 25").click()
    expect(page.get_by_text("in five minutes")).to_be_visible()

    page.goto(url_of(server) + "#/diagnostics")
    page.get_by_role("button", name="Start test").click()
    expect(page.get_by_text("Running,")).to_be_visible()

    page.goto(url_of(server) + "#/map")
    expect(page.locator("svg.map circle")).to_have_count(4)

    page.get_by_role("button", name="Log out").click()
    expect(page.get_by_role("button", name="Log in")).to_be_visible()
    page.close()
    server.shutdown()


def hostile_names(browser):
    """Names sent by devices must appear as text and never run."""
    server, router = mock_device.serve(port=0, password=PASSWORD)
    original = router.devices

    def devices():
        data = original()
        data["neighbors"][0]["name"] = "<img src=x onerror=window.broken=1>"
        data["hosts"][0]["name"] = "<script>window.broken=1</script>"
        return data

    router.devices = devices
    page = browser.new_page()
    watch(page, "names")
    log_in(page, server)
    page.goto(url_of(server) + "#/devices")
    expect(page.get_by_text("<img src=x", exact=False)).to_be_visible()
    if page.evaluate("window.broken"):
        problems.append("names: a device name was run as code")
    page.close()
    server.shutdown()


def log_in(page, server):
    page.goto(url_of(server))
    page.get_by_label("Admin password").fill(PASSWORD)
    page.get_by_role("button", name="Log in").click()
    expect(page.get_by_role("heading", name="Shared radio")).to_be_visible()


def every_page(browser, shots):
    server, _ = mock_device.serve(port=0, password=PASSWORD)
    for width in (1280, 390):
        for scheme in ("light", "dark"):
            label = f"{width}px {scheme}"
            context = browser.new_context(viewport={"width": width, "height": 900}, color_scheme=scheme)
            page = context.new_page()
            watch(page, label)
            log_in(page, server)
            for name, heading in PAGES.items():
                page.goto(url_of(server) + "#/" + name)
                expect(page.get_by_role("heading", name=heading, exact=True).first).to_be_visible()
                if name == "thread":
                    page.wait_for_timeout(100)
                no_sideways_scrolling(page, f"{label} {name}")
                if shots:
                    page.screenshot(path=str(shots / f"{name}-{width}-{scheme}.png"), full_page=True)
            context.close()
    server.shutdown()

    server, _ = mock_device.serve(port=0, scenario="wifi")
    page = browser.new_page(viewport={"width": 390, "height": 800})
    watch(page, "wifi setup")
    page.goto(url_of(server))
    expect(page.get_by_role("heading", name="Connect to your Wi-Fi")).to_be_visible()
    no_sideways_scrolling(page, "wifi setup")
    if shots:
        page.screenshot(path=str(shots / "wifi-390-light.png"), full_page=True)
    page.close()
    server.shutdown()


def usb_answers():
    """What the integration's panel.py would answer."""
    router = mock_device.Router(scenario="fair")
    values = {"health": "Fair", "health_reason": "Some messages to devices are failing.", "failed_messages": 3.4,
              "channel_busy": 1.5, "damaged_frames": 0.2, "thread_role": "leader", "thread_network_name": "ha-thread-1a2b",
              "network_devices": 3, "thread_neighbors": 3, "thread_children": 2, "thread_routers": 2,
              "radio_rx_frames": 4200, "radio_tx_frames": 3900, "routed_in_packets": 812, "routed_out_packets": 790}
    devices = router.devices() | {"hosts": []}  # the app knows no registered names
    hours = [{"attempts": 90, "lost": lost, "busy": None if lost is None else 1.0}
             for lost in [0.6, 0.4, None, None, 0.9, 1.4, 2.2, 3.9, 5.1, 3.4]]
    return {
        "info": {"mode": "usb", "name": "Thread radio", "version": "0.1.0-beta.4", "hostname": "",
                 "password_set": True, "wifi_setup": False},
        "session": {"csrf": ""},
        "status": {"mode": "usb", "name": "Thread radio", "version": "0.1.0-beta.4", "has_network": True,
                   "values": values},
        "devices": devices,
        "topology": router.topology(),
        "history": {"interval_s": 3600, "hours": hours},
        "events": {"events": [{"time": "2026-12-29T15:00:00+00:00", "text": "Device connected: kitchen-plug"}]},
        "thread": {"mode": "usb", "has_network": True, "role": "leader", "network_name": "ha-thread-1a2b",
                   "ext_pan_id": "1122334455667788"},
    }


def serve_ha(context, dark, narrow):
    """Home Assistant as far as the panel sees it: its two files and a data connection."""
    host = """<!DOCTYPE html><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><style>body{margin:0}</style><body>
<script type="module">
await import('/esp_thread_router_static/panel.js');
const DATA = %s;
window.calls = []; window.menu = 0;
addEventListener('hass-toggle-menu', () => window.menu++);
const panel = document.createElement('esp-thread-radio-panel');
panel.narrow = %s;
panel.hass = { themes: { darkMode: %s }, dockedSidebar: 'docked', callWS: async (message) => {
  window.calls.push(message.method + ' ' + message.path);
  if (window.broken && !['info', 'session', 'history', 'events'].includes(message.path)) {
    throw { message: 'The OpenThread Border Router app does not answer.' };
  }
  return message.method === 'POST' ? {} : DATA[message.path];
} };
document.body.append(panel);
</script>""" % (json.dumps(usb_answers()), "true" if narrow else "false", "true" if dark else "false")

    def answer(route):
        path = route.request.url.removeprefix(HA).split("?")[0].split("#")[0]
        if path == "/":
            return route.fulfill(body=host, content_type="text/html")
        if path == "/esp_thread_router_static/panel.js":
            return route.fulfill(path=str(INTEGRATION / "frontend" / "panel.js"), content_type="text/javascript")
        name = path.removeprefix("/esp_thread_router_static/pages/")
        file = INTEGRATION / "www" / name
        if name != path and file.is_file():
            kinds = {".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".svg": "image/svg+xml"}
            return route.fulfill(path=str(file), content_type=kinds[file.suffix])
        problems.append(f"usb: asked for {path}")
        return route.fulfill(status=404)

    context.route(HA + "/**", answer)


def usb_mode(browser, shots):
    for width in (1280, 390):
        for dark in (False, True):
            label = f"usb {width}px {'dark' if dark else 'light'}"
            # The browser prefers the opposite: Home Assistant's setting has to win.
            context = browser.new_context(viewport={"width": width, "height": 900},
                                          color_scheme="light" if dark else "dark")
            serve_ha(context, dark, width < 870)
            page = context.new_page()
            watch(page, label)
            page.goto(HA + "/")
            frame = page.frame_locator("iframe")
            expect(frame.get_by_role("heading", name="Failed messages per hour, last 24 hours")).to_be_visible()
            expect(frame.locator("nav a")).to_have_text(
                ["Overview", "Devices", "Network map", "Thread network", "Diagnostics"])
            expect(frame.get_by_role("button", name="Log out")).to_have_count(0)
            expect(frame.locator(".scale")).to_contain_text("%")
            expect(frame.get_by_text("Interrupted by own")).to_have_count(0)
            expect(frame.locator("html")).to_have_attribute("data-theme", "dark" if dark else "light")
            background = frame.locator("body").evaluate("e => getComputedStyle(e).backgroundColor")
            if (background == "rgb(255, 255, 255)") == dark:
                problems.append(f"{label}: does not follow Home Assistant's dark mode ({background})")
            inner = page.frames[1]
            for name, heading in USB_PAGES.items():
                inner.evaluate(f"location.hash = '#/{name}'")
                expect(frame.get_by_role("heading", name=heading, exact=True).first).to_be_visible()
                page.wait_for_timeout(100)
                width_over = inner.evaluate("document.documentElement.scrollWidth - window.innerWidth")
                if width_over > 0:
                    problems.append(f"{label} {name}: page is {width_over} px wider than the screen")
                if shots:
                    page.screenshot(path=str(shots / f"usb-{name}-{width}-{'dark' if dark else 'light'}.png"))
            expect(frame.get_by_text("Failed Thread messages")).to_be_visible()
            hidden = inner.evaluate("""() => { location.hash = '#/diagnostics'; const box = document.querySelector('.scroll.wrap');
                return box ? box.scrollWidth - box.clientWidth : 0; }""")
            if hidden > 1:
                problems.append(f"{label}: {hidden} px of the values table are off the screen")
            expect(frame.get_by_text("Lost Thread messages")).to_have_count(0)
            expect(frame.get_by_role("button", name="Start test")).to_have_count(0)
            if "POST topology" not in page.evaluate("window.calls"):
                problems.append(f"{label}: opening the map did not ask the routers")
            if width < 870:
                page.get_by_role("button", name="Open the menu").click()
                if page.evaluate("window.menu") != 1:
                    problems.append(f"{label}: the menu button does nothing")
            context.close()

    context = browser.new_context()
    serve_ha(context, False, False)
    page = context.new_page()
    watch(page, "usb app stopped")
    page.add_init_script("if (window === top) window.broken = true;")
    page.goto(HA + "/")
    frame = page.frame_locator("iframe")
    expect(frame.get_by_text("does not answer")).to_be_visible()
    page.evaluate("window.broken = false")
    # It tries again by itself.
    expect(frame.get_by_role("heading", name="Failed messages per hour, last 24 hours")).to_be_visible(timeout=15000)
    context.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--screenshots")
    args = parser.parse_args()
    shots = pathlib.Path(args.screenshots) if args.screenshots else None
    if shots:
        shots.mkdir(parents=True, exist_ok=True)
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch()
        for test in (first_run, login_and_actions, hostile_names):
            try:
                test(browser)
            except AssertionError as error:
                problems.append(f"{test.__name__}: {str(error)[:600]}")
        try:
            every_page(browser, shots)
        except AssertionError as error:
            problems.append(f"pages: {str(error)[:600]}")
        try:
            usb_mode(browser, shots)
        except AssertionError as error:
            problems.append(f"usb_mode: {str(error)[:600]}")
        browser.close()
    for problem in problems:
        print("FAILED:", problem)
    print("Web interface tests passed" if not problems else f"{len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
