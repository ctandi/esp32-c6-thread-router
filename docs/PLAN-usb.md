# Plan: USB mode

Written 2026-12-29. Built the same day except the hardware test (U7); see the boxes and the log of PLAN.md. It adds to [PLAN.md](PLAN.md); its decisions D1 to D11, traps and rules for a run (section 10.1) apply here too. Work through U1 to U8 in order. Tick a box only after the check really ran, and write results into the log of PLAN.md.

## Goal

1. An ESP32-C6 plugged into the computer that runs Home Assistant works as its Thread radio. Wi-Fi on the chip stays off, so Wi-Fi and Thread no longer share its radio.
2. Home Assistant shows the same kind of diagnostics as the web interface: as entities, and as pages in the sidebar.
3. It is chosen in the web installer and set up with a few clicks.

Wi-Fi mode stays the main mode and works as before, without anything running on a server.

## How it works

| | Wi-Fi mode (today) | USB mode (new) |
|---|---|---|
| The board does | everything: radio, Thread, routing, web interface | radio only |
| Thread and routing run | on the board | in Home Assistant's own app "OpenThread Border Router" |
| Board can be placed | anywhere with Wi-Fi | next to the Home Assistant computer |
| Wi-Fi and Thread share the radio | yes | no |
| Thread keeps running while Home Assistant restarts | yes | while only Home Assistant restarts: yes. While the computer or the app restarts: no |
| Diagnostics | web interface, integration, MQTT | integration, with pages in the sidebar |
| Updates | over the network | over USB with the web installer |

What USB mode does **not** fix: other 2.4 GHz networks nearby, weak signal, and interference from USB 3 ports. Never promise "no losses".

## Limits of this run

- **The owner's router is not a test device**, and neither is the owner's Home Assistant. The router is in a 7-day run until 2027-01-03. Do not flash, restart, update or log in to it.
- **A spare board may be connected over USB.** Use it only if it is an ESP32-C6 on this PC **and** the owner's router answers on the network at the same time. The start message must allow it. Save its flash memory first.
- The test network must be a new one with its own random key. Never load the owner's Thread network into a test.
- Never publish a stable release. Post nothing in the owner's name, including on Espressif's or Home Assistant's issue pages.

## Decisions

| # | Decision | Why |
|---|---|---|
| S1 | The board becomes a **radio** (OpenThread RCP). Home Assistant's official app does the rest | The app is maintained by the Home Assistant team, routes Thread to the whole home network and is set up in Home Assistant automatically. Rejected: running the whole router on the board and tunnelling the network through USB. It needs a privileged app of our own, and Thread would reach only the Home Assistant computer. Also rejected: our own app with a second border router, which would duplicate the official one. |
| S2 | A **separate small firmware** in `firmware-usb/`, sharing the `board` component | OpenThread is built either as a radio or as a full router; one image cannot be both. |
| S3 | Same flash layout, program at 0x10000, settings area untouched | Going back to Wi-Fi mode without erasing keeps the settings and the Thread network stored on the board. |
| S4 | ESP-IDF stays at **v5.5.7** (D10), plus Espressif's own USB fix as a small patch | v5.5.7 loses the USB connection after minutes to hours. The fix is in `release/v5.5` but not in a release yet. Remove the patch when a 5.5 release contains it. |
| S5 | Diagnostics come from the app's **web API**, translated by our integration | The radio itself knows very little. The app counts per device and for the whole network. |
| S6 | The sidebar pages **reuse `web/`**, with the data source exchanged | One design, one set of texts, one place to fix a bug. |
| S7 | The installer offers USB mode only after it **ran on a real board for 24 hours** (U7) | The known faults show up only after hours on real hardware. A simulated radio cannot reveal them. |
| S8 | Values that mean something different get **their own name** | The app does not report the same "messages given up" counter as our firmware. Using the same name would invite wrong comparisons. |

## Facts found while planning

Checked on 2026-12-29. Look them up again in the pinned versions before relying on them.

**USB faults in ESP-IDF** ([#18490](https://github.com/espressif/esp-idf/issues/18490), [#19343](https://github.com/espressif/esp-idf/issues/19343), [#17432](https://github.com/espressif/esp-idf/issues/17432))

- False "USB disconnected" reports stop the radio. Fixed in `release/v5.5` by commit `617eca95516883974498dd92e773cfddcdc4acfc`: `usb_serial_jtag_connection_monitor.c` and `usb_serial_jtag_ll.h`.
- The send buffer is smaller than one message, so messages are cut without an error. Commit `5a987e7cd93f333d832b007ce7f6c3947bf81744` enlarges it, but in the example's `esp_ot_config.h` only. Our own configuration must do the same.
- `write()` still reports success when the buffer is full. A user's patch sends with `usb_serial_jtag_write_bytes()` instead, which takes a message whole or not at all.
- With logging off, USB can stay dead after plugging in. Users report two remedies: flushing after each write, and one software restart after power-on.
- Reported by others, not by us: an ESP32-C6 without the fix failed about twice in 13 hours and ran 5 days with it. A XIAO ESP32C6 with v5.5.7, the fix and 2,048-byte buffers ran 48 hours with 10 Matter devices ([source, CC0](https://github.com/miyabiver39/xiao-esp32c6-thread-rcp)).

**Home Assistant's app** ([source](https://github.com/home-assistant/app-openthread-border-router), 3.5.0, slug `core_openthread_border_router`)

- Only for 64-bit systems (aarch64 and amd64). It needs Home Assistant OS, the kind with apps.
- **Hardware flow control is on by default and must be off** for this chip. With it off, the app also stops the port from restarting the chip. Baud rate 460800; USB ignores the number.
- Its web API listens on port 8081, by default only inside Home Assistant. The integration can take the address from the entry of Home Assistant's own `otbr` integration.
- When the app has no Thread network yet, `otbr` gives it Home Assistant's **preferred** network. Existing devices should therefore keep working. This must be confirmed on hardware.
- App and v5.5.7 both speak radio interface version 12.
- It accepts a radio over the network (`network_device`), which allows tests with a simulated radio.

**Web API** (ot-br-posix v2026.11.0)

- `/api/node`, `/api/devices`, `/api/actions` (`getNetworkDiagnosticTask`, `updateDeviceCollectionTask`), `/api/diagnostics`, `/node/coprocessor/version`.
- **`/node/dataset/active` contains the network key.** Never read it in our code.

## U1: Radio firmware

- [x] `firmware-usb/`, based on ESP-IDF's `examples/openthread/ot_rcp` (CC0), USB transport, Wi-Fi and coexistence not built in, logs off.
- [x] The two fixes as a patch or a local copy of the component, with source commit and licence noted. The build must **stop with an error** if the patch no longer fits. Send and receive buffers of at least 2,048 bytes.
- [x] Decide after reading the source whether whole-message sending and the remedy for the dead USB port are needed as well. Write the reason into the log.
- [ ] A disconnected or restarted host must not stop the radio for good. It recovers without being unplugged. *(open: only read in the source, the radio firmware has never run on a board)*
- [ ] `board` component: the board file at 0xF000 is read, the antenna switch is driven, the light shows "waiting for Home Assistant" and "in use". Without a board file, a stored board is used. If there is neither, no pins are driven, as in Wi-Fi mode. *(open: built, board choice tested on the PC; no board or light seen)*
- [x] Our version number is part of the radio's version text, so Home Assistant can read it.
- [x] Never write to or erase our settings in the storage area.
- [x] `tools/build.sh` and CI build both firmwares. A size check and a PC test for the board choice are included.

## U2: Test setup on the PC

- [x] In Docker, on its own network and not the host's: `otbr-agent` in the version the app uses, OpenThread's simulated radio, and simulated Thread devices: at least one more router, one powered end device and one sleeping device.
- [x] Save real answers of the web API as test data, after replacing keys and addresses.
- [x] A throwaway Home Assistant OS in a virtual machine (this PC has KVM), with the official app connected to the simulated radio through `network_device`. If this does not work after a reasonable try, note it and move the automatic setup to the owner's list. Do not leave the machine running.

## U3: Diagnostics

The integration turns the app's answers into the same data formats as our local API (`status`, `history`, `devices`, `topology`, `thread`, `events`).

| Web interface today | In USB mode |
|---|---|
| Lost messages, 24 hours | **Failed messages**: the error rate the app reports for each directly connected device, averaged. Hourly values are kept by the integration |
| Channel busy | From the app's counters, as change over time, not since the start |
| Damaged packets, packets sent and received | From the app's counters |
| Devices, type, signal, failed, last heard | Yes, per directly connected device |
| Network map | Yes |
| Role, channel, network name, routers, children | Yes |
| Events | Role changes, radio lost and back, app restarted, devices come and gone |
| Health rating | Yes, with its own rules. "Not enough traffic" stays a valid answer |
| Interrupted by own Wi-Fi, radio mode, priority, radio test | **Not shown.** One sentence says why |
| Wi-Fi signal, chip memory, temperature | **Not shown** |
| Repeated transmissions | Not available from the app |

- [x] `shared/entities.yaml` marks which values exist in which mode. The generator and `docs/entities.md` follow.
- [x] **Do not drain batteries.** Every 30 seconds only the app's own node is asked. Other routers are asked every 15 minutes and when a page with a map is opened. Sleeping devices are never asked directly; their values come from the router they are attached to.
- [x] Counters that jump back after a restart must not create false peaks.
- [x] Hourly values survive a Home Assistant restart. Written at most once an hour, because many run on an SD card.
- [x] No keys in entities, pages, logs or the diagnostics download. A test searches all output for the test network's key.
- [ ] App stopped, radio unplugged, old app version: entities become unavailable, the page says in plain words what is wrong, and everything recovers by itself. *(open in part: stop and start of the app recovered by itself; after unplugging the simulated radio the app had to be started by hand)*

## U4: Setting it up in Home Assistant

- [x] The integration first asks: "Router in my Wi-Fi" or "Radio plugged in over USB". Discovery of Wi-Fi routers stays as it is. Existing entries keep working.
- [x] USB with the app present and running: take its address from Home Assistant's `otbr` entry, check, done. Our own Wi-Fi routers also have such an entry and must not appear in this list.
- [x] USB without the app: show the serial ports and offer to install the app, set port and flow control, switch on start at boot, and start it. Say what will be done before doing it.
- [x] **If the app is already installed with another radio, change nothing.** Explain it and stop. The user might lose a working network.
- [x] The USB identification is the same for all ESP32 boards of this kind. Never pick a port automatically; ask which one, and warn if another integration already uses it. *(a port used by another integration is refused, not only warned about)*
- [x] Home Assistant without apps (Container): accept an address of a self-run OpenThread border router, and point to the manual.
- [x] A version entry shows when a new radio firmware exists and links to the installer. It has no install button and can be switched off, because it asks our web page once a day.
- [x] Tests for all paths, including the refusals. hassfest and HACS checks stay green.

## U5: Pages in the sidebar

- [x] A sidebar entry "Thread radio" with Overview, Devices, Network map, Thread network and Diagnostics. Only for administrators.
- [x] The pages come from `web/`. `api()` in `web/ui.js` gets an exchangeable data source: the router's own API as today, or Home Assistant's authenticated connection. Suggested: a small panel that shows our page in a frame from the same address and hands it the data source. Then the styles of both sides cannot mix.
- [x] Which pages and rows appear comes from the data ("mode": "usb"), not from copies of the pages. The chart keeps its scale and unit.
- [x] No address of ours delivers diagnostics without a Home Assistant login. The page files themselves contain no data.
- [ ] Works on a phone, in the companion app's web view, in light and dark. Follows Home Assistant's setting for dark mode. *(open: phone width, light, dark and Home Assistant's setting were checked in a browser; the companion app was not)*
- [x] The files are packed into the integration by a tool, with a CI check that they match `web/`. The size limit for the router's own pages stays.
- [x] `tools/web_test.py` covers both modes. Screenshots looked at in 390 and 1280 pixels.

## U6: Installer and texts

- [x] Installer: after the board, a second choice: "Standalone over Wi-Fi" or "Plugged into Home Assistant over USB", each with one sentence on who it is for. Built and tested, but **switched off until U7 has passed**.
- [x] Releases contain the radio firmware with checksum. Older releases without it still work on the page. The update list for Wi-Fi routers must never contain the radio firmware; a test checks that.
- [x] Going from Wi-Fi to USB and back, with and without erasing: described and tested with the simulated board.
- [x] Manual, one section with one action per step: install, plug in, set up, move an existing network, check, update, go back. Advice: USB 2 port or an extension cable, only the board's own USB socket, a cable that carries data.
- [x] Moving a network: make sure that it is the **preferred** one in Home Assistant before the board is changed. Never tell users to copy keys around by hand.
- [x] README, FAQ, troubleshooting, boards page and [PLAN.md](PLAN.md) sections 1, 2 and 5 mention both modes. The shared radio stays described honestly for Wi-Fi mode.
- [x] A form or field for USB feedback.

## U7: Hardware test (decides whether USB mode is offered)

Only with a spare board, see the limits above. The app's `otbr-agent` runs in Docker on this PC, with the test network.

- [ ] Installed with the published kind of files on an erased board. `otbr-agent` starts and becomes leader.
- [ ] A small test program keeps requests running over USB for one hour and counts missing answers. Expected: none.
- [ ] **24 hours without a radio reset, timeout or restart**, with a script that logs once a minute. The run may end earlier; the script goes on by itself and the result is read later.
- [ ] Ten restarts of the app, ten resets of the board: the radio is back every time.
- [ ] Switch to Wi-Fi mode and back without erasing: settings are still there.
- [ ] Moved to the owner's list: plugging in from cold ten times, a real Thread device, and the comparison with Wi-Fi mode.

**If there is no spare board, or a check fails:** everything else is still finished and pushed, the installer choice stays off, and README and release notes say that USB mode is in preparation. Never relax this to get it out.

## U8: Beta 4 and finish

- [x] CI is green. Version `0.1.0-beta.4` everywhere, release notes with what ran on hardware and what did not. It also contains the scale on the lost messages chart.
- [x] Published as a pre-release. Check the **published** files as for beta 3, now for both firmwares.
- [x] The Wi-Fi firmware must not change its behaviour. All existing tests pass.
- [x] Log, boxes and open points in PLAN.md. Test containers and the virtual machine are removed.
- [x] Summary for the owner in plain language: what works, what ran on hardware, what did not, what to do next.

## For the owner

- [ ] **A second ESP32-C6 board**, best another XIAO ESP32C6. It makes U7 possible while the present router keeps running. Plug it into the PC before the run and leave the PC on for 24 hours.
- [ ] After 2027-01-03: evaluate the 7-day run first. Its figures are the "before" of the comparison.
- [ ] Real test in Home Assistant with the second board, following the new manual section. It should join the existing Thread network as a second border router, so nothing needs pairing again.
- [ ] Plug the radio out and in ten times, wait half a minute each time, and check that it comes back.
- [ ] After a week: compare lost and failed messages of both modes together. A powered Thread device, such as a plug, makes this far more meaningful than a button that is asleep most of the time.

## Later

- Updating the radio from Home Assistant while the app is stopped.
- The sidebar pages for Wi-Fi routers too.
- Boards with an ESP32-H2, which has no Wi-Fi at all.
- Reporting our test results to Espressif, if the owner wants that.
