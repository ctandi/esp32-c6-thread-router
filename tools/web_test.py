#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Clicks through the web interface against the mock device.

  pip install playwright==1.66.1 pyyaml && playwright install chromium
  tools/web_test.py [--screenshots DIR]

Fails on script errors, blocked content, and pages wider than a phone screen.
"""

import argparse
import pathlib
import sys

from playwright.sync_api import expect, sync_playwright

import mock_device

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
        browser.close()
    for problem in problems:
        print("FAILED:", problem)
    print("Web interface tests passed" if not problems else f"{len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
