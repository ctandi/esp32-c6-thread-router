# Plan: more boards, beta 3, being found

Written and carried out 2026-12-27. Results are in the log of PLAN.md. It adds to [PLAN.md](PLAN.md); its decisions D1 to D11, traps and rules for a run (section 10.1) apply here too. Work through N1 to N7 in order. Tick a box only after the check really ran, and write results into the log of PLAN.md.

## Goal

1. The web installer offers more ESP32-C6 boards, marked as experimental, with a request for feedback.
2. These are published as the pre-release `v0.1.0-beta.3`.
3. After that, people who search for an ESP32-C6 Thread border router can find the project.

## Limits of this run

- **The owner's router is not a test device.** It is in daily use and in a 7-day run until 2027-01-03. Do not flash, restart, update or log in to it. Do not press its update entry in Home Assistant.
- **A spare board may be connected over USB.** Use it only if it is an ESP32-C6 on this PC **and** the owner's router answers on the network at the same time. Only then is it certain that it is another board. The start message must allow it. Save its flash memory first.
- **Without a spare board nothing of this runs on hardware.** That does not stop the beta, but the release notes, README and installer must say so. Never write "tested" or "supported" for a board that nobody has tried.
- Never publish a stable release. Post nothing on forums, other repositories or social networks in the owner's name.

## Decisions

| # | Decision | Why |
|---|---|---|
| B1 | **One firmware for all boards**, plus a small board file that the installer writes | The boards differ in a few pins only. Separate firmwares would need separate update lists, and a router could fetch the wrong one. |
| B2 | The board file is a 4 KB block at **0xF000** | 0xB000 to 0xFFFF is unused, so the partition table stays as it is (it is frozen). Updates over the network and factory reset do not touch it. |
| B3 | An unknown board drives **no pins** | Today every board is treated as a XIAO until the setting is changed, so GPIO 3, 14 and 15 are switched on boards where they may do something else. |
| B4 | One list, **`shared/boards.yaml`**, creates everything else | Like `shared/entities.yaml`: firmware table, web interface, installer, docs and issue form cannot drift apart. |
| B5 | The installer offers only boards the **released** firmware knows | `main` can be ahead of the release. The list is therefore attached to each release. |

## N1: Research

Start with the board lists of [arduino-esp32](https://github.com/espressif/arduino-esp32/blob/master/boards.txt) (22 entries with this chip on 2026-12-27) and [Zephyr](https://github.com/zephyrproject-rtos/zephyr/tree/main/boards). Then search for boards that are sold widely but missing there.

First candidates, because they are easy to buy: Espressif ESP32-C6-DevKitC-1 and DevKitM-1, Waveshare ESP32-C6-Zero, the "SuperMini" boards, M5Stack NanoC6, DFRobot Beetle and FireBeetle 2, Adafruit Feather, SparkFun Thing Plus and Qwiic Pocket, Unexpected Maker TinyC6, WeAct Mini, Olimex ESP32-C6-EVB. Further ones from the lists if the facts are there.

For each board find out:

- exact name, maker, product page, flash size
- BOOT button: is it GPIO 9?
- light: pin, on when high or low, plain or addressable (RGB)
- antenna switch: pins and levels
- does the USB socket lead to the chip's **own USB**, or to a separate serial chip?
- pins that must be set for the board to stay powered
- anything connected to a pin we would drive

- [x] A board is **offered** only if all of this holds: at least 4 MB flash; own USB reachable (setup over USB and the log use it); radio works without a power or antenna trick we cannot confirm; the pins we drive are confirmed by the maker's schematic or pin table, **or** by two independent sources. Arduino and Zephyr count as sources; shop pages, forum posts and AI answers do not.
- [x] If only the light is unclear, offer the board without a light.
- [x] Clones sold under one name ("SuperMini") differ. Offer them without light unless several makers' pin tables agree.
- [x] Write everything to `docs/boards.md`: offered boards with sources, and boards left out with the reason. Copy facts, not text or files from others.

Aim for quality: six well-documented boards are better than twenty guesses.

## N2: Board list and firmware

- [x] `shared/boards.yaml` with id, number, name, flash, button, light (pin, polarity, kind), antenna pins, sources, status (`tested` or `experimental`). Numbers are stored on routers: 0 (XIAO) and 1 (other board) stay, new ones are only added at the end, none is ever reused.
- [x] Extend the generator, including `--check` in CI. `board.c` works from the table; no `if` per board.
- [x] The external antenna setting appears only for boards that have the switch.
- [x] RGB lights through ESP-IDF's RMT driver, dim, written only when the light changes. Leave them out if this costs more than 20 KB or needs another component.
- [x] Board file: marker, format version, board number, checksum. The firmware reads it with a raw flash read and never writes it. Damaged, missing or unknown means "no board file".

Which board applies, at every start:

| Situation | Board |
|---|---|
| Valid board file that differs from the last one applied | the board file; remember that it was applied |
| Board stored in the settings | the stored one |
| Neither, but Wi-Fi is stored | **XIAO**: an installation from beta 1 or 2 |
| Neither, and no Wi-Fi stored | other board, no pins driven |

**Trap:** `settings_save` writes only values that differ from the ones in memory. An existing XIAO therefore has **no** stored board, and changing the default would silently turn it into "other board" and stop driving its antenna switch. Always write the result of the table explicitly, before any pin is driven.

- [x] PC tests for the whole table, damaged board files, a choice changed by hand that survives a restart, factory reset, and an update from beta 2 on a XIAO.
- [x] API, `docs/api.yaml`, mock device and web interface use the new list. Unknown values are refused.

## N3: Test builds and installer

- [x] Build the firmware once. Create one board file per offered board and check each against the list.
- [x] `tools/build_site.py`: one manifest per board and channel, all pointing to the same firmware file. The manifest name stays "ESP Thread Router". Releases without a board list (beta 1 and 2) still build.
- [x] Installer page: a plain selection list above the button, with nothing chosen at first, so nobody installs for the wrong board by accident. Order: tested, experimental, "Other or unknown board (no light)". Next to an experimental board: *"Experimental: nobody has reported a test on this board yet. Please tell us how it went"*, with a link to the board report form.
- [x] Say which USB socket to use on boards with two.
- [x] `tools/site_test.py`: every board loads the right manifest and board file, the button stays off until a board is chosen, erasing is still asked.
- [x] Size limit, API, web, integration and secret checks pass locally or in CI. Run heavy local jobs one after the other; the PC crashed once while several ran.
- [ ] **With a spare board only:** install from an erased board, restart, update from beta 2 to this build with settings kept, light, button for 5 seconds. **Not done: no spare board was connected.**

## N4: README and feedback

- [x] README: short table of boards with status. Say clearly that all except the XIAO are experimental and that **any feedback is welcome, also "it just works"**, with a link to the form.
- [x] Correct the README's outdated link to the beta 1 release notes.
- [x] Update `docs/tested-boards.md`, the manual, troubleshooting and PLAN.md section 11.
- [x] Board report form: selection list with the offered boards and "another board"; ask for light, button, Wi-Fi signal and running time.

## N5: Release beta 3

- [x] All of N2 to N4 is pushed and CI is green.
- [x] Version `0.1.0-beta.3` in `firmware/version.txt`, the integration's manifest, mock device and manual. Release notes in `docs/releases/`, with an honest list of what was not run on hardware. Their first paragraph appears in the router and Home Assistant.
- [x] `release.yml` attaches the board list. Tag, wait for the release and the web page.
- [x] Check the **published** files: checksum, signature against the owner's key, version, every manifest and board file, update list.
- [x] Tell the owner that Home Assistant will offer beta 3, and to wait with it until the 7-day run has been evaluated.

## N6: Being found

Starting point on 2026-12-27: a web search for the repository's own name did not show it. No homepage link on GitHub, no sitemap, and only one web page. Several similar projects exist, one with almost the same name. What sets this one apart: installing from the browser, web interface, diagnostics, signed updates.

**On GitHub**

- [x] Set the homepage link to the web installer. Sharpen the description: "ESP32-C6 Thread border router", Home Assistant, Matter, web installer.
- [x] Complete the topics (20 at most, only fitting ones).
- [x] README: the first two sentences say what it is in the words people search for. Clear headings, useful picture descriptions, no keyword lists.
- [x] Create a preview picture (1280 x 640) in the project's style. GitHub accepts it only by hand, so it goes on the owner's list.

**On the project's web page**

- [x] `tools/build_site.py` also turns the manual, boards, troubleshooting and a new FAQ into web pages in the same plain style, with navigation. The Markdown files stay the only source.
- [x] The FAQ answers real questions briefly and honestly, such as: Can one ESP32-C6 be a Thread border router? Does it work with Home Assistant and Matter? Why do messages get lost with one radio? Which boards work?
- [x] Every page: its own title and description, canonical address, preview data (Open Graph), one main heading. Structured data only for facts; no ratings or invented reviews.
- [x] `sitemap.xml` with real change dates. A `robots.txt` in a project folder has no effect, so do not add one.
- [x] Nothing loaded from other sites, no tracking, no cookies.
- [x] Automatic checks: titles and descriptions present and different, links work, sitemap matches the pages, no sideways scrolling on a phone.
- [x] IndexNow (Bing and others) tells search engines about changed pages from `pages.yml`. It sends only public page addresses. A failure must not stop publishing.

**Not allowed:** hidden text, pages made only for search engines, bought or swapped links, posts in the owner's name, claims that were not measured. Nobody can promise a position in Google.

- [x] Look up Google's current documentation for Search Console and structured data before following a rule; blog posts on this are often outdated.

## N7: Finish

- [x] Log, boxes and open points in PLAN.md. CI is green.
- [ ] Summary for the owner in plain language: offered boards, left-out boards, what ran on hardware and what did not, published links, what to do next.

## For the owner, afterwards

- [ ] Google Search Console: add the web page and submit the sitemap. The run writes exact steps, one action each, into the summary. Google's confirmation code goes into the page afterwards.
- [ ] Upload the preview picture on GitHub.
- [ ] Optional: introduce the project in the Home Assistant community forum. This probably helps more than anything technical. The run leaves a draft in the summary, not in the repository; the owner checks, changes and posts it.
- [ ] After 2027-01-03: evaluate the 7-day run, then install beta 3.
- [ ] After three to four weeks: look at Search Console together.
