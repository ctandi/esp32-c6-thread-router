# Project plan

Status: **planning finished, no firmware yet** (26 December 2026).

This is the working document for the project. It says what we build, why, in which order, and how we know a step is done. If reality disagrees with the plan, change the plan in the same commit as the code.

Unfamiliar words are explained in the [glossary](#glossary).

## 1. Goal

Firmware that turns one ESP32-C6 board into a Thread border router: it connects Thread devices to the home network over Wi-Fi, with no second radio chip and no add-on running on a server.

It should be:

1. **Easy to install**: from a web page over USB, with no tools to install.
2. **Easy to understand**: a web interface that says in plain language whether the network is healthy.
3. **Observable**: the same diagnostics in Home Assistant, over MQTT and through a local API.
4. **Easy to keep current**: signed updates over the network that undo themselves if they fail.
5. **Honest**: about the limits of the hardware and about being written with AI.

**Second mode, in preparation (from 0.1.0-beta.4):** the board is only the Thread radio, plugged into Home Assistant over USB, and Home Assistant's OpenThread Border Router app runs the network. It has its own plan, [PLAN-usb.md](PLAN-usb.md). Everything else in this document is about the Wi-Fi mode.

### Not planned

- Being a Matter controller. Home Assistant or another controller does that.
- Cloud services or usage tracking.
- Zigbee or Bluetooth. They would compete for the same radio.
- Thread or Matter certification.

## 2. One radio: the main limitation

The ESP32-C6 has **one 2.4 GHz radio**, shared between Wi-Fi and Thread. While it handles Wi-Fi, it cannot hear Thread.

Espressif [documents this](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/coexist.html):

| Combination | Espressif's rating | What it means for us |
|---|---|---|
| Wi-Fi client + Thread router | supported, performance unstable | Our normal operation. Expect some packet loss. |
| Wi-Fi access point + Thread router | **not supported** | The setup hotspot may only run while Thread is off. |
| Bluetooth scanning + Thread router | not supported | No Bluetooth features. |

Espressif recommends two chips with separate antennas for border router products. In Wi-Fi mode we can **reduce** the loss and **show** it. We cannot remove it. Only USB mode ([PLAN-usb.md](PLAN-usb.md)) takes Wi-Fi out of the picture; how much that helps is not measured.

### 2.1 What we know

Checked in the source of ESP-IDF v5.5.7 or, where marked *, v5.5.4:

- Listening for Thread has the lowest radio priority. Normal sending and receiving is one step higher ("low"), timed frames and confirmations two steps higher ("middle"). `esp_ieee802154_set_coex_config()` can change this while running, except for confirmations.
- A frame cut off by the chip's own Wi-Fi is reported to OpenThread as "channel access failure", the same as a busy channel. **OpenThread's `mTxErrCca` counter mixes both.**
- The driver calls `esp_coex_ieee802154_coex_break_notify()` each time Wi-Fi cuts off a frame or a confirmation we were sending. Counting those calls tells us how often our own Wi-Fi was to blame. The rest is a good estimate for a busy channel, not an exact figure, because cut-off confirmations are in one counter but not in the other.
- For battery devices, OpenThread tries a message **once** per wake-up, for up to four wake-ups. For other neighbours it tries 16 times.* `otLinkSetMaxFrameRetriesIndirect()` can raise the first number.
- Frames missed while the radio was on Wi-Fi leave no trace in the normal driver. They cannot be counted.

An earlier build on our board showed about 39 % "channel access failures" on Thread channel 26. We do not know how much came from the chip's own Wi-Fi and how much from other networks. Separating them is the first diagnostic to build.

### 2.2 Always active

| Measure | Why |
|---|---|
| Keep our own Wi-Fi traffic low: one compact status request every 5 s and only while a page is visible, MQTT only on change and at most every 30 s, network map only on request | Every Wi-Fi packet interrupts Thread |
| Download updates in small pieces with pauses | A fast download would block Thread for its whole duration |
| No Bluetooth, no hotspot during operation | Unsupported combinations |
| After losing Wi-Fi: try the known channel first, then search with growing pauses up to 5 min | A search over all channels blocks Thread |
| Create a new network on channel 25, 20 or 15, away from the Wi-Fi channel; measuring is left to the channel advisor | Reduces interference by other Wi-Fi traffic. It does not help against sharing one radio. Measuring drops the Wi-Fi connection, which would disturb the first setup. |
| Raise the tries per wake-up for battery devices from 1 to 4 | More chances while the device listens. Check the benefit by measurement. |
| Restart through the watchdog if the Wi-Fi driver hangs | [Known problem](https://github.com/espressif/esp-idf/issues/18838) in this combination |
| Leave ESP-IDF power management off (`CONFIG_PM_ENABLE=n`) | Linked to the same problem |

### 2.3 Radio mode

| Mode | Behaviour | idle / normal / timed |
|---|---|---|
| Balanced | Espressif's default | idle / low / middle |
| Prefer Thread | Thread wins more often, Wi-Fi becomes slower | low / middle / high |
| Automatic | Switches between the two based on measurements | |

**Automatic** follows fixed rules in plain, tested C code:

- Decide every 15 minutes, and only with at least 200 Thread sending attempts in that time. Otherwise change nothing.
- Switch to *Prefer Thread* if more than 5 % of attempts were interrupted by own Wi-Fi or more than 2 % of messages were lost, **and** Wi-Fi is healthy.
- Return to *Balanced* at once if Wi-Fi drops or the gateway stops answering, and then wait 6 hours before trying again.
- Return after four quiet periods in a row (below 1 %).
- Write every change with its reason to the event list.

These limits are starting values. Until measurements show a benefit, *Balanced* is the default and *Automatic* is labelled "experimental".

### 2.4 Tools for the user

- **Radio test:** the user picks a mains-powered Thread device. The router pings it for 5 minutes in each mode, alternating twice, then shows the results and suggests the better mode. It says "no clear difference" when that is the case.
- **Channel advisor:** measures all Thread channels, compares them with the Wi-Fi channel and recommends one. The move uses a pending dataset, so devices follow without pairing again. An optional automatic mode acts at most once a week and is off by default.
- **Advice that fits the situation**, in this order of effect:
  1. Add a mains-powered Thread device. It listens all the time and repeats messages to this router up to 15 times. Battery devices then connect to it.
  2. Add a second border router.
  3. Improve the Wi-Fi signal: weak Wi-Fi needs more radio time.
  4. Change the Thread channel, or set the home router to a fixed Wi-Fi channel.
- **Expert setting:** the threshold for "channel busy" (default -75 dBm). Only useful if the channel is busy because of others.

### 2.5 Checked and rejected for now

| Idea | Reason |
|---|---|
| Longer Wi-Fi sleep (`WIFI_PS_MAX_MODEM`) | Espressif warns that broadcasts can be lost. Device discovery depends on them. |
| Scheduled Wi-Fi times (Wi-Fi 6 "target wake time") | Open reports of [lost data](https://github.com/espressif/esp-idf/issues/18623) and [disconnects](https://github.com/espressif/esp-idf/issues/18352) with FRITZ!Box routers. Look again after 1.0. |
| Turning Wi-Fi sleep off | Espressif: in shared operation Wi-Fi sleeps outside its time slice anyway. |
| Highest priority for listening | Would starve Wi-Fi, and with it the connection to the home network. |

**The real fix is Ethernet.** With a cheap W5500 module the chip needs no Wi-Fi and the radio belongs to Thread. This is the first big feature after 0.1.0.

### 2.6 Being open about it

The limitation appears in the README, the web flasher **before** installation, the first-run assistant, permanently on the Overview page together with the measured values, in the manual, and as "Interrupted by own Wi-Fi" in Home Assistant and MQTT. No text may promise "reliable" or "loss-free" operation.

## 3. Decisions

| # | Decision | Reason |
|---|---|---|
| D1 | Build on **ESP-IDF** and its OpenThread border router library, not ESPHome | Ready-made firmware must create or join a Thread network at runtime. ESPHome's documented setup fixes the network at build time, and we found no OTBR REST API in its source. |
| D2 | Write **our own web server**; do not use Espressif's `esp_ot_br_server` as is | It has no login and sends `Access-Control-Allow-Origin: *`, so other websites may be able to read the Thread network key. We may reuse parts of it (Apache-2.0). |
| D3 | **MQTT and our own Home Assistant integration**, both in the first release | Project owner's decision. One shared entity list keeps them in step (section 7). |
| D4 | Licence **MPL-2.0** | Commercial use is allowed and changes to our files must be published when distributed. GPL-3.0 is stricter, but its fit with Espressif's precompiled radio libraries is unclear. |
| D5 | Two update slots, **4 MB flash minimum** | Failed updates can be undone. The current image fits (section 5). |
| D6 | **Signed updates**, without locking the chip | Protects the update path. Owners can still flash anything over USB. |
| D7 | Web interface in plain HTML, CSS and JavaScript, no framework | Small, no large dependency tree, still readable in five years. |
| D8 | Build in Espressif's **Docker image**, locally and in CI | The same result everywhere. |
| D9 | One repository for firmware, integration, web flasher and docs | One version number, one place to look. |
| D10 | **ESP-IDF v5.5.7**, fixed | The 5.5 line is proven on our board. It contains [Espressif's fix](https://github.com/espressif/esp-idf/commit/743fe1c27) from October 2026 for an interrupt problem when Wi-Fi and Thread share the radio. We did not find that fix in v6.1.1. |
| D11 | Test against a **local** Home Assistant and MQTT broker in Docker | The live system stays untouched, and tests can run unattended |

Move to the 6.x line once it contains the fix. That is a separate change after 0.1.0.

## 4. Structure

```text
firmware/              ESP-IDF project
  main/                start-up only
  components/
    board/             pins, antenna switch, LED, button
    settings/          stored settings, factory reset
    net_wifi/          Wi-Fi connection
    provisioning/      first setup: Improv over USB, setup hotspot
    thread_br/         the only component that calls OpenThread
    events/            recent messages shown to the user
    util/              small helpers without hardware calls
    diagnostics/       counters, rates, health rating
    radio_tuner/       radio mode, radio test, channel advisor
    http_server/       web server, login, local API
    otbr_rest/         endpoints Home Assistant's OTBR integration expects
    mqtt_bridge/       MQTT and Home Assistant discovery
    updater/           update check, download, verification, rollback
  test/                tests that run on a PC
web/                   web interface source, embedded in the firmware
custom_components/esp_thread_router/   Home Assistant integration (HACS layout)
shared/entities.yaml   single list of all diagnostics
site/                  GitHub Pages web flasher
tools/                 mock device, code generator, device tests
docs/                  manual, this plan
```

Rules that keep it maintainable:

- Only `thread_br` takes the OpenThread lock. Everything else asks it for a copy of the data. Calling OpenThread without the lock causes rare, hard-to-find crashes.
- `diagnostics` produces one snapshot. The web interface, API, MQTT and the integration all read that snapshot, so they always agree.
- Calculations live in plain C without hardware calls, so they can be tested on a PC.

### Known traps

| Trap | What to do |
|---|---|
| The native radio needs one more `eventfd` than Espressif's example reserves. Without it the chip restarts every ~8 s after Wi-Fi connects. | Reserve at least 4, plus 1 if TREL is enabled. |
| `sdkconfig.defaults` only applies when `sdkconfig` is created. | Never commit `sdkconfig`. Delete it after changing defaults. |
| XIAO C6 antenna switch: GPIO3 low enables it, GPIO14 high selects the external antenna. | `board` sets this before the radio starts. |
| `libopenthread_br.a` is precompiled. Options that change OpenThread's internal data structures can break it without an error message. | Avoid `OPENTHREAD_HEADER_CUSTOM` where possible. Build the channel advisor on `otLinkEnergyScan`, not on OpenThread's channel manager. |
| Default Thread credentials trigger Home Assistant's "insecure network" warning. | Always generate random credentials. |
| Devices delivered with a new partition table cannot be changed by an update. | Finalise section 5 before the first public release. |

## 5. Flash layout (4 MB)

| Partition | Offset | Size | Purpose |
|---|---|---|---|
| bootloader | `0x0` | 32 KB | |
| partition table | `0x8000` | 4 KB | |
| otadata | `0x9000` | 8 KB | which slot starts |
| *(free)* | `0xB000` | 20 KB | reserve |
| ota_0 | `0x10000` | 1984 KB | firmware slot A |
| ota_1 | `0x200000` | 1984 KB | firmware slot B |
| nvs | `0x3F0000` | 64 KB | settings and Thread network |

- The radio firmware of USB mode uses the same partition table and only writes ota_0, so switching between the modes keeps the settings.
- Settings are at the **end**, so a combined image flashed from `0x0` does not overwrite them. Reinstalling from the browser without erasing keeps the settings.
- The web interface is embedded in the firmware, so both always match.
- **Size budget:** a slot holds 2,031,616 bytes. The earlier build is 1,791,408 bytes without MQTT, signed updates or our interface, but with parts we drop (command line, iperf, second-chip updater). CI warns above 1,850,000 bytes and fails above 1,930,000.
- The web interface gets at most 60 KB compressed.

## 6. Diagnostics

Collected every 10 seconds, with rates over the last 5 minutes.

| Group | Values | Source |
|---|---|---|
| Health | Good / Fair / Poor plus the reason in one sentence | calculated |
| Packet loss | share of Thread messages given up after all retries | `otLinkGetCounters` |
| Shared radio | frames cut off by own Wi-Fi | counted transmit failures with the coexistence error in `ieee802154_inner_transmit_failed` (linker option `--wrap`; runs in an interrupt, so keep it in IRAM and only count) |
| Channel busy | estimate: access failures minus the interruptions above, never below zero; also retries and damaged packets | `otLinkGetCounters` |
| Traffic | packets in and out for Thread and for border routing | `otThreadGetIp6Counters`, border routing counters |
| Devices | direct neighbours with signal, link quality, error rate, last contact | `otThreadGetNextNeighborInfo` |
| Names | host and service names that devices registered | SRP server |
| Map | routers and their children | `otMeshDiagDiscoverTopology`, only on request |
| Network | role, channel, partition, other border routers | OpenThread |
| Wi-Fi | signal, channel, reconnects | ESP-IDF |
| System | uptime, free memory and its lowest value, restart reason, temperature, version | ESP-IDF |

Packet loss needs an honest definition. We only know about packets **this router** sent or received damaged. We cannot count packets the radio missed while busy with Wi-Fi. The interface has to say so, and offers a ping test to a chosen device for an end-to-end measurement.

The last 24 hours are kept in memory as hourly values. They are shown relative to now, because the router may not know the time.

**Diagnostic file:** one button creates a file for bug reports. It never contains Wi-Fi passwords, the Thread network key, PSKc, tokens or the full dataset. A test enforces this.

## 7. Interfaces

### Web interface

Pages: Overview, Devices, Network map, Thread network, Diagnostics, Updates, Settings. Usable on a phone, light and dark, by keyboard. English first, with all text in one file so translations are easy.

A **mock device** (`tools/mock_device.py`) serves the interface with sample data, so it can be developed, tested and photographed without hardware.

#### Design

The reference is [`docs/design/overview.html`](design/overview.html). Open it in a browser. Use its colours, spacing, tables and tone for all pages and for the web flasher.

It should feel like a good measuring instrument: calm, precise, made to be read.

| Do | Do not |
|---|---|
| Tables and thin lines | Boxes inside boxes, grids of cards |
| Square corners, 3 px at most | Large rounded corners, pill-shaped labels |
| One accent colour; green, amber and red only for states | Gradients, glass effects, glows, shadows |
| System font, figures aligned in columns | Web fonts, oversized numbers |
| Words for states: "Fair", "Weak" | Emoji, icons in coloured tiles, colour as the only signal |
| Lead with the conclusion, then the numbers | Welcome banners, slogans |
| Say what happened and what to do | "Oops!", exclamation marks, praise |
| Movement only when something changes | Decorative animation |

Check every page as a screenshot at 390 and 1280 pixels, light and dark, against this table.

### Local API

Under `/router/v1/`, because Espressif and OTBR already use `/api/`. Documented with OpenAPI. Changes that break clients need a new version number.

### Home Assistant: border router

Home Assistant's built-in *OpenThread Border Router* integration manages the Thread network. We provide the endpoints it calls (`/node`, `/node/ba-id`, `/node/ext-address`, `/node/dataset/active`, `/node/dataset/pending` and others). The `python-otbr-api` library that Home Assistant uses runs as a compatibility test in CI.

### Home Assistant: diagnostics

| | Our integration | MQTT |
|---|---|---|
| For | Home Assistant users | openHAB, ioBroker, Node-RED and existing MQTT users |
| Needs | installation through HACS | an MQTT broker |
| Discovery | mDNS | Home Assistant MQTT device discovery |
| Update button | yes | yes |

`shared/entities.yaml` lists every value once: key, name, unit, type, icon. A generator creates the MQTT discovery table, the integration's entity descriptions and the documentation table. CI fails if they are out of date.

To avoid duplicates, the router does not send Home Assistant MQTT discovery while our integration is connected, unless the user forces it.

## 8. Security

**Protects against:** other devices and websites in the home reading the Thread key or changing settings; manipulated updates.
**Does not protect against:** someone with the board in hand, or someone who can already record traffic in the home network.

- The admin password is chosen during first setup. There is no default password.
- Browser login uses a session cookie (`HttpOnly`, `SameSite=Strict`) and protection against forged requests. Repeated wrong passwords are slowed down.
- No cross-origin access. Requests with an unknown `Host` header are refused.
- Separate, revocable tokens for our integration and for Home Assistant's border router integration.
- Home Assistant's border router dialog only takes an address, but its HTTP library accepts credentials in it: `http://ha:TOKEN@192.168.1.50`. **This is based on reading the code and is tested in M0.** The fallback is in section 10.1.
- The connection is plain HTTP. A certificate the browser trusts is not practical on a local device. The manual must say this.
- The setup hotspot runs only without stored Wi-Fi, or after holding the button, and stops after 10 minutes. USB setup is the recommended way, because an open hotspot does not protect the Wi-Fi password.
- Logs never contain secrets.

## 9. Updates

1. The router checks a small file on GitHub Pages once a day at a random time. This can be switched off.
2. It shows the new version in the web interface, MQTT and Home Assistant.
3. The user starts the update. Automatic installation is optional and off by default.
4. The firmware is downloaded over HTTPS into the unused slot. Size, checksum and **signature** are checked.
5. The router restarts and tests itself: Thread stack running, web server answering, Wi-Fi connected. If Wi-Fi is missing, running 10 minutes without a crash counts as success, so a Wi-Fi outage does not undo a good update.
6. If the test fails or the chip crashes, it returns to the previous version.

There is a stable and a beta channel. A file can also be uploaded by hand.

**Signing key:** created once by a script on the owner's PC, stored there and as a GitHub Actions secret, with an offline copy kept by the owner. If it is lost, no installed router can be updated over the network again. If it leaks, others can create updates that routers accept. It never appears in the repository, in logs or in an AI chat.

People who build their own version use their own key.

## 10. Milestones

The plan is made to be carried out **in one run without questions**. If the run is interrupted, the ticked boxes and the [log](#log) show where to continue.

### 10.1 Rules for the run

1. Work through M0 to M9 in order. Do not stop between them.
2. Do not wait for the owner. Decide with the table below, write the decision into the log, continue.
3. A check that needs a person goes to the [owner's list](#103-for-the-owner-afterwards) and stays unticked. It does not block the next milestone.
4. If something fails after three clearly different attempts, switch the feature off, describe the problem in the log and continue with everything that does not depend on it.
5. Stop only if the board could be damaged, a secret might become public, or nothing useful is left to do.
6. Commit and push after each working step, so nothing is lost.

| If this happens | Do this |
|---|---|
| Home Assistant does not accept a login inside the address | Allow only addresses that the user enters as "Home Assistant server" for these endpoints. All others need a login. |
| Less than 60 KB of memory stays free | First remove the command line, then reduce Wi-Fi and network buffers, then the 24-hour history. Below 40 KB, leave out MQTT over TLS. |
| Firmware exceeds the size limit | First remove the OpenThread command line and logs, then the network map. Never one of the two update slots. |
| Board does not respond | Restore the backup from M0. If that fails, continue with PC tests only. |
| No second Thread device connected | Build and test everything else. *Balanced* stays the default mode. |
| Home network or internet unavailable | Continue with PC tests and repeat the check at the end. |

### 10.2 Steps

**M0: Foundation**

- [x] Confirm by chip type and MAC address that the connected board is the development board. Never write to another one.
- [x] Save a full copy of its flash memory outside the repository, readable only by the owner. This also keeps the old Thread network.
- [x] Build a minimal border router with v5.5.7 in Docker and flash it.
- [x] Record size, free memory after 1 hour and time until Thread is ready.
- [x] Start Home Assistant and Mosquitto in Docker. Test the login inside the address there.

**M1: Skeleton**

- [x] Folder structure, fixed versions, licence headers. A fresh clone builds with one command.
- [x] CI: build, tests, size limit, secret scan. Issue and pull request templates.

**M2: Core firmware**

- [x] Final partition table, settings, Wi-Fi with the reconnect rules from 2.2.
- [ ] Setup over USB (Improv) and hotspot, the latter with Thread off.
- [x] Create a network with random credentials on a channel away from Wi-Fi, or join an existing one.
- [ ] Button: 5 s for setup, 12 s for factory reset. LED states.
- [x] Test on the board: erased board to working network by script; 50 restarts; recovery after the test network was gone.

**M3: Updates**

- [x] Signing, check, slow download, upload, self-test, rollback.
- [x] Test on the board: a good update works; wrong signature, damaged file and a reset during download change nothing; firmware that crashes on purpose is undone.

**M4: API, login, border router for Home Assistant**

- [x] Login, tokens, local API, OTBR endpoints, mock device.
- [x] `python-otbr-api` passes against mock and board. The Docker Home Assistant adds the router.
- [x] A test calls every address without login and expects a refusal.

**M5: Diagnostics and radio**

- [x] Snapshot, rates, 24-hour history, health rating, diagnostic file.
- [x] Interruptions by own Wi-Fi counted separately.
- [ ] Radio modes, automatic rules, radio test, channel advisor.
- [x] Tests on the PC for all calculations and rules, including counter overflow and rapid switching.
- [ ] `tools/radio_bench.py` compares the modes with a second Thread board. Run it if one is connected and publish the numbers, also if they are disappointing.

**M6: Web interface**

- [x] All pages and the first-run assistant, following the design reference, at most 60 KB.
- [x] Automatic browser tests with the mock device, screenshots checked against the design table.

**M7: MQTT**

- [x] Connection with optional TLS, discovery, availability, update entity.
- [x] Entities appear in the Docker Home Assistant and survive restarts of broker and Home Assistant.

**M8: Home Assistant integration**

- [x] Discovery, setup, token renewal, entities, update entity, diagnostics download.
- [x] Tests, hassfest and HACS validation pass. No duplicates together with MQTT.

**M9: Beta release**

- [x] Web flasher on GitHub Pages, manual, troubleshooting, list of tested boards.
- [x] Separate review of login, API and updates that looks only for security problems. Fix what it finds.
- [x] Publish `v0.1.0-beta.1` as a pre-release. Check that the published files install on the board.
- [x] Start a long-term test that writes restarts, memory and losses to a file.
- [x] Summary for the owner in plain language: what works, what does not, what was not tested.

### 10.3 For the owner, afterwards

- [x] Make an offline copy of the signing key.
- [ ] Read the README and look at the web interface.
- [ ] Test button and LED.
- [ ] Install from the web page on an erased board.
- [ ] Pair a real Thread device with a phone.
- [x] Add the router and the integration to the live Home Assistant.

**v0.1.0** follows when this list is done and the router has run for 7 days without a crash. Only the owner publishes it.

**Done since:** more boards, beta 3 and the web pages for search engines ([PLAN-boards.md](PLAN-boards.md), which ends with its own list for the owner).

**Next:** USB mode, planned in [PLAN-usb.md](PLAN-usb.md). The board becomes a Thread radio plugged into Home Assistant, as an addition to the standalone Wi-Fi mode.

### 10.4 Later

1. **Ethernet** with a W5500 module, the real answer to the shared radio.
2. More boards and translations, ESP-IDF 6.x.
3. TREL: Thread connections between border routers over the home network.
4. Real device names from Home Assistant in the web interface.

Version 1.0 needs 30 days of stable operation on at least three installations.

## 11. Hardware

All boards are listed in `shared/boards.yaml`, from which the firmware table, the installer's list and [boards.md](boards.md) are made (see [PLAN-boards.md](PLAN-boards.md)).

| Board | Status |
|---|---|
| Seeed Studio XIAO ESP32-C6 | development board, tested |
| All others in boards.md | experimental: pins from the makers' documents, not run on the board |

"Supported" means someone tested that release on that board.

**A second board matters for the radio work.** The router can count its own interruptions alone, but it cannot measure end-to-end loss without a partner. A second ESP32-C6 or ESP32-H2 connected to the same PC makes that possible.

## 12. Working method

- Small commits that each build. Tests on the PC first, then on the board.
- Never report a hardware check as passed unless it ran on hardware.
- Versions follow [SemVer](https://semver.org). Firmware and integration share one version number.
- A stable release needs green CI, the device test and the owner's approval.

### Private files

They live in `~/.config/esp-thread-router/`, never in the repository:

| File | Content | Created by |
|---|---|---|
| `dev.json` | Wi-Fi login for the test board | owner, with `tools/dev_setup.sh` |
| `signing-key.pem` | key for signing updates | script in M3 |
| `backup-*.bin` | copy of the board's flash memory | script in M0 |

Tools read them directly. Their content is never printed, logged or committed.

## Log

Newest entry first: date, milestone, what was decided or measured, and why.

- **2026-12-29, chart scale and USB mode planned ([PLAN-usb.md](PLAN-usb.md)):**
  - The lost messages chart had no scale. It now shows percent on the left, and its height is at least 6 %, so that small losses do not look dramatic. Checked in the browser tests in both sizes and colour schemes. It reaches routers with the next version.
  - Interim reading of the 7-day run after 49.8 hours: no restart, 1 Wi-Fi reconnect, lowest free memory 87,748 bytes, lost messages 0.0 %, **interrupted by own Wi-Fi 29 %**, channel busy 7 %. There was too little Thread traffic to judge losses.
  - That share is the reason for a USB mode without Wi-Fi on the chip. Espressif's fix for the known USB faults is in `release/v5.5` since 2026-12-24, but not in v5.5.7.
- **2026-12-27, more boards, beta 3 and search engines ([PLAN-boards.md](PLAN-boards.md)):**
  - **Boards:** 19 named boards and "other board", from one list (`shared/boards.yaml`). Pins come from the makers' schematics or two independent sources; all 49 source links answered. Elegoo's source repository could not be confirmed as Elegoo's on their own site. For the "SuperMini", USB and flash size rest on one source (the Arduino variant), and its light is not used. Left out: Soldered NULA Mini (USB through a serial chip) and boards not checked yet.
  - **Not as planned:** the list has no button field, because BOOT is on GPIO 9 on every board checked. A factory reset now keeps the board choice, so that a XIAO updated over the network does not turn into "other board". The XIAO must be chosen by name, because without it the antenna switch stays off.
  - **Checked on the PC and in CI:** board selection rules and board files (PC tests), API and web interface against the mock, installer with a simulated board, firmware build (1,642,496 bytes signed, the colour light driver adds 8.3 KB). **Not run on any board:** there was no spare one, and the owner's router was left alone.
  - **Release `v0.1.0-beta.3`** (pre-release). Checked afterwards: checksums, signature against the owner's key, version, all 20 manifests and board files and the update list as served.
  - **Being found:** manual, boards, troubleshooting and a new FAQ are pages of the web site, with sitemap and preview picture; repository homepage, description and 20 topics set. IndexNow answered 202 (received, key check pending). No structured data was added: Google needs ratings for software results, no longer shows FAQ results and does not support site names in a subfolder. Whether any search engine lists the pages is not known yet.
- **2026-12-27, 7-day run started (about 13:58):** The owner updated the router from beta 1 to beta 2 on its Updates page, added the integration through the Marketplace on Home Assistant 2026.12.3, and moved the router to its own power supply. All 30 entities report, no errors in the Home Assistant log, Wi-Fi signal -53 dBm, one battery-powered Matter device connected. Home Assistant's history now replaces `tools/long_test.py`. Evaluate from 2027-01-03: restarts, memory, Wi-Fi reconnects, lost messages.
- **2026-12-27, Marketplace:** The owner wants the integration added through the Marketplace (built into Home Assistant 2026.11, formerly HACS), and it stays optional beside MQTT. The repository already qualified; categories, connectivity, a dark icon and instructions were added. Read in Home Assistant 2026.12.3: without a normal release the Marketplace installs from `main` and offers every commit as an update, unless "Include pre-releases" is chosen. Adding it on a real Home Assistant is left to the owner.
- **2026-12-27, `v0.1.0-beta.2`:** A new version that cannot connect to Wi-Fi is now undone after 10 minutes, and the health rating averages the Wi-Fi signal. On the board, tried as updates over USB (`tools/board_test.py trial`): a build without Wi-Fi was rejected by its self-test and the router was back on the old version after 616 s; a beta 2 build was accepted, with Thread and the border router running. The published file has the right checksum and signature; installing it over the network from beta 1 is left to the owner. The steadier health rating is shown by the PC test only.
- **2026-12-27, a test spoiled:** The development PC crashed during the first run of the no-Wi-Fi test. The power cut undid the new firmware before its self-test had judged it, so the run was repeated.
- **2026-12-27, web installer:** The owner found no way to erase. On a board that already runs this firmware, ESP Web Tools hides the question about erasing, and for the same version also the install entry. The page now always offers installing and then asks about erasing. `tools/site_test.py` checks this with a simulated board; it fails without the change. The page had also claimed that a first installation always erases, which was wrong.
- **2026-12-27, review of login and updates (reading the code only):** One gap, not fixed yet: if a new firmware cannot connect to Wi-Fi at all, the self-test accepts it after 10 minutes, because the home network might be down. Going back to the previous version would be the safer choice. Planned for the next beta, with a test on the board.
- **2026-12-27, USB:** Opening the USB port with `tools/device.py` restarts the board (restart reason "USB"). Its description said otherwise.
- **2026-12-26, first hour of the published beta on the board,** no Thread device attached: no restart, no Wi-Fi reconnect, free memory steady at 161 KB (lowest 101,924 bytes). 62 of 63 readings answered; one request timed out about 80 s after the start, with nothing in the event list. 16 % of Thread transmissions were cut off by Wi-Fi (379 attempts). Losses could not be measured without a device. **Open for the next version:** with a Wi-Fi signal around -75 dBm the health rating flips between Good and Fair; it needs different limits for getting worse and getting better.
- **2026-12-26, M9:** `v0.1.0-beta.1` published as a pre-release with web flasher and update list. The published files, fetched from the web page, were written to the erased board: working network 31 s later, and the router reached GitHub to check for updates. Ten more restarts passed (20 to 22 s). The installer page was opened in a browser; installing through its button has not been tried. Publishing the page failed once, because GitHub accepts it only from `main`; the release now starts that job there. The long-term test writes to `long-test.csv` on the development PC (not in the repository).
- **2026-12-26, M7 and M8, on the board:** `tools/mqtt_test.py` passes: 30 entities including the update, unavailable without the broker, back after restarts of broker and Home Assistant, gone while the integration has access and back afterwards. Encrypted MQTT connects with the right certificate and refuses a wrong one. The router announces `_esp-thread-router._tcp` and `_meshcop._udp` on the network. Home Assistant finding it by itself is only covered by unit tests, because Docker does not pass those announcements on.
- **2026-12-26, M2 and M5, what stays open:** The setup hotspot has not been tried (the development PC has no Wi-Fi), nor the button and light. The radio test has not run, because no Thread device is connected; asking for one that does not exist is refused.
- **2026-12-26, M5, channel measurement:** The first version did not work on the board: one dropped measurement left OpenThread waiting, and the router sent nothing until a restart. ESP-IDF 5.5.7 does not report a dropped measurement. The router now gives up after a short wait, repeats the channel, and releases any scan seen stuck. Wi-Fi wins against almost every measurement, so Thread gets priority for each single one. All 16 channels are then measured (six of six runs), but Wi-Fi usually loses its connection (five of six runs, 1 to 2 s, once 27 s). Gentler settings were tried and either measured nothing or dropped Wi-Fi too. Therefore: the advisor runs in the background and the page fetches the result, a new network is no longer measured first, and page and manual say that Wi-Fi drops.
- **2026-12-26, M3, on the board:** `tools/board_test.py updates` passes: downloads with another signing key, damaged, under a wrong version number or with a wrong checksum are refused; uploads with another key, damaged or unsigned are refused; a reset at 21 % of a download changes nothing; a good update takes 51 s including the restart and passes its self-test; a crashing firmware is undone; upload by hand works. Two faults were found and fixed. An unsigned upload was accepted right after a signed attempt for the same program, because that attempt's signature was still in the flash behind the new data; the block is now erased before checking. And the progress of the previous attempt stayed visible while the next one started.
- **2026-12-26, M4, on the board:** 103 of 103 access checks pass, including every address without login. `python-otbr-api` passes all 14 checks, including removing and restoring the network. Home Assistant in Docker added the real board as border router and through the project's integration (30 entities).
- **2026-12-26, M2, on the board:** 50 restarts over USB, each back within 20 to 28 s (average 22 s), never less than 157,640 bytes free.
- **2026-12-26, M5, interruption count checked on the board:** The first hook also counted Wi-Fi cutting off replies to received messages, which are not among the router's own transmissions. It now counts in the driver function every failed transmission passes (checked: 27 Wi-Fi breaks, 27 cut off, 27 "channel not available"). A build fails if a new ESP-IDF renames that function. With no Thread devices attached, between 3 % and 22 % of transmissions were cut off over five minutes, and more in the first minute after start. So few messages make the percentage jumpy, so the health rating now needs 50 transmissions instead of 20 before it judges.
- **2026-12-26, M2, radio found no network:** Once, after the board had been erased over USB while Wi-Fi and Thread were running, the Wi-Fi scan found no network at all, not even the neighbours'. It stayed so across resets over USB and with an earlier build that had worked. A short deep sleep, which powers the radio part down, cured it. It did not happen on the second try. Likely cause (not proven): a restart by software resets the radio hardware, a reset over USB does not. The firmware now resets it on every start, as a precaution. `tools/board_test.py setup` passed afterwards from an erased board (137 s to a working network).
- **2026-12-26, M0, one hour on the board** (the early build without web server, diagnostics or MQTT): 217,080 bytes free after one hour, never below 213,056, no restart. OpenThread logged "Invalid RIO prefix length, ignored" 35 times: something in the home network sends an announcement it does not accept.
- **2026-12-26, M8, on the PC only:** In Home Assistant 2026.12.3 (Docker) against the pretend router: setup, wrong password, one sensor per value plus the update entity, update button, redacted diagnostics download, login again after a revoked token, removal. 18 unit tests (they cover network discovery, which Docker cannot show), hassfest and HACS validation pass. Not yet tried with the board.
- **2026-12-26, M6:** All pages and the first-run steps, 18.8 KB compressed (limit 60 KB). Browser tests pass at 1280 and 390 px in light and dark with the pretend router; screenshots checked against the design table. Phone menu wraps instead of scrolling.
- **2026-12-26, M5:** PC tests cover the rate calculations including counter overflow, the 24-hour history, health rating, radio switching rules including rapid switching, radio test verdict and channel choice. `tools/radio_bench.py` is written but **not run**: only one board is connected, so *Balanced* stays the default.
- **2026-12-26, M1:** A fresh clone builds with `tools/build.sh --no-sign` (checked on the PC). The first run on GitHub passed: PC tests, firmware build, size limit (68 % of the slot) and secret search. A `util` component (JSON and hex) was added to the structure.

- **2026-12-26, M0, measured on the XIAO ESP32-C6 (rev v0.2, 4 MB):** Board identified by chip type and address. Full flash backup made and verified, kept outside the repository. Firmware size 1,380,352 bytes signed (slot 2,031,616). With a stored network: Wi-Fi address after 7 s, border router started after 7 s, Thread leader 15 s after start; 217,740 bytes of memory free right after start. The one-hour value is not yet measured.
- **2026-12-26, M0:** Home Assistant (current stable image, Docker) sends a login written into the router address (`http://ha:TOKEN@host`). Checked against a stand-in server on the PC. No address allowlist needed.
- **2026-12-26, M0:** Two start-up faults found on the board and fixed. Radio sharing must be switched on before Thread starts listening, otherwise Wi-Fi does not connect after a restart. The small C print library cannot print 64-bit numbers and crashed the status line, so it is switched off.
- **2026-12-26, M0:** A small `events` component (recent messages for the user) was added to the structure in section 4.

- **2026-12-26, planning:** ESP-IDF v5.5.7 chosen (D10). Radio measures defined from the driver source. Nothing measured yet.
- **2026-12-29, USB mode and beta 4 ([PLAN-usb.md](PLAN-usb.md)):** U1 to U6 and U8 done. **U7 not run: there is no second board.** The radio firmware has never run on hardware, so the installer choice is off.
  - Sizes: Wi-Fi firmware 1,642,496 bytes, radio firmware 265,568 bytes.
  - Both USB fixes are applied as patches (`firmware-usb/patches`). Whole-message sending was added as well, because the old way can silently drop bytes. The radio restarts once after power-on against the dead USB port (ESP-IDF 17432); neither effect is measured. No patch for receiving: v5.5.7 logs errors there and carries on (read in the source).
  - Tested with Home Assistant OS 18.4 in a virtual machine (Core 2026.12.4, app 3.5.0) and a simulated radio on a virtual USB port: the dialog listed the port, installed and configured the app, and the values and sidebar pages appeared.
  - Found there and fixed: until the app has collected its device list, it cannot be asked about itself by its long address, so every value stayed unavailable. It is now asked by the short address. The Docker simulation had hidden this.
  - Seen there: after unplugging the radio the app ends in "error" and may need a manual start. This is in the troubleshooting guide.
  - Differences from the plan: the channel is not shown in USB mode (only the dataset has it, and that holds the key); a port in use is refused.
  - The secret scanner stopped CI on a made-up key in a test. The test now uses words, and that one old line is listed in `.gitleaksignore`.
  - Published files of beta 4: checksums, versions, signature, update list and web files checked. The page offers no radio firmware. The Wi-Fi firmware of beta 4 has not run on a board either.

## Glossary

| Word | Meaning |
|---|---|
| Border router | Connects the Thread network with the home network |
| CI | Automatic builds and tests on GitHub |
| Dataset | All data of a Thread network, including its key. Treat it like a password. |
| ESP-IDF | Espressif's official development kit |
| HACS | Community store for Home Assistant extensions |
| Improv | Standard for setting up Wi-Fi from the browser over USB |
| Matter | Smart home language that can run over Thread |
| MQTT | Simple messaging system used by many smart home programs; needs a broker |
| NVS | Area in flash memory for settings |
| OTA | Update over the network |
| OTBR | OpenThread Border Router, the common open-source implementation |
| Rollback | Automatic return to the previous version |
| SRP | How Thread devices register their names |
| TREL | Thread connections between border routers over Wi-Fi or Ethernet |

## Sources

- [ESP-IDF: RF coexistence on the ESP32-C6](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/coexist.html)
- [ESP-IDF: OTA and rollback](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/system/ota.html)
- [ESP-IDF: signed updates without Secure Boot](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/security/secure-boot-v2.html)
- [Espressif Thread Border Router SDK](https://github.com/espressif/esp-thread-br)
- [ESPHome OpenThread component](https://esphome.io/components/openthread/)
- [Home Assistant: OpenThread Border Router](https://www.home-assistant.io/integrations/otbr/)
- [Home Assistant: MQTT update entity](https://www.home-assistant.io/integrations/update.mqtt/)
- [python-otbr-api](https://github.com/home-assistant-libs/python-otbr-api)
- [ESP Web Tools](https://esphome.github.io/esp-web-tools/)
- [Improv over serial](https://www.improv-wifi.com/serial/)
