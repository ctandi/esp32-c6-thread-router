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

### Not planned

- Being a Matter controller. Home Assistant or another controller does that.
- Cloud services or usage tracking.
- Zigbee or Bluetooth. They would compete for the same radio.
- Thread or Matter certification.

## 2. The main limitation

The ESP32-C6 has **one 2.4 GHz radio**, shared between Wi-Fi and Thread. While it handles Wi-Fi, it cannot hear Thread.

Espressif [documents this](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/coexist.html):

| Combination | Espressif's rating | What it means for us |
|---|---|---|
| Wi-Fi client + Thread router | supported, performance unstable | Our normal operation. Expect some packet loss. |
| Wi-Fi access point + Thread router | **not supported** | The setup hotspot may only run while Thread is off. |
| Bluetooth scanning + Thread router | not supported | No Bluetooth features. |

Espressif recommends two chips with separate antennas for border router products. This project does not remove that limit. It keeps Wi-Fi traffic low, measures the effect and shows it. The README must always say this.

An earlier build on a Seeed XIAO ESP32-C6 showed about 39 % "channel busy" failures on Thread channel 26 while Wi-Fi used the overlapping channel 13. That is why the channel advisor (section 6) is a core feature.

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

### Still open: ESP-IDF version

Candidates are **v6.1.1** (newer, supported longer) and **v5.5.7** (the 5.5 line is proven on our board). v5.5.6 and v6.1.1 contain the same OpenThread revision.

Rule: use v6.1.1 if it passes every milestone 0 check, otherwise v5.5.7. Then pin the exact version.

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
    diagnostics/       counters, rates, health rating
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
| Radio congestion | share of attempts where the channel was busy; retries; damaged packets | `otLinkGetCounters` |
| Traffic | packets in and out for Thread and for border routing | `otThreadGetIp6Counters`, border routing counters |
| Devices | direct neighbours with signal, link quality, error rate, last contact | `otThreadGetNextNeighborInfo` |
| Names | host and service names that devices registered | SRP server |
| Map | routers and their children | `otMeshDiagDiscoverTopology`, only on request |
| Network | role, channel, partition, other border routers | OpenThread |
| Wi-Fi | signal, channel, reconnects | ESP-IDF |
| System | uptime, free memory and its lowest value, restart reason, temperature, version | ESP-IDF |

Packet loss needs an honest definition. We only know about packets **this router** sent or received damaged. We cannot count packets the radio missed while busy with Wi-Fi. The interface has to say so, and offers a ping test to a chosen device for an end-to-end measurement.

**Channel advisor:** measures all Thread channels, compares them with the Wi-Fi channel, recommends one and can move the network there. The move uses a pending dataset so devices follow without pairing again.

**Diagnostic file:** one button creates a file for bug reports. It never contains Wi-Fi passwords, the Thread network key, PSKc, tokens or the full dataset. A test enforces this.

## 7. Interfaces

### Web interface

Pages: Overview, Devices, Network map, Thread network, Diagnostics, Updates, Settings. Usable on a phone, light and dark, by keyboard. English first, with all text in one file so translations are easy.

A **mock device** (`tools/mock_device.py`) serves the interface with sample data, so it can be developed, tested and photographed without hardware.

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
- Home Assistant's border router dialog only takes an address, but its HTTP library accepts credentials in it: `http://ha:TOKEN@192.168.1.50`. **This is based on reading the code and must be tested in milestone 0.** Fallback: allow only the address of the Home Assistant server.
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

**Signing key:** created once by the project owner, stored as a GitHub Actions secret, with an offline backup. If it is lost, no installed router can be updated over the network again. If it leaks, others can create updates that routers accept. It never appears in the repository, in logs or in an AI chat.

People who build their own version use their own key.

## 10. Milestones

Work on one at a time. A milestone is done when every check passes and the result is written down here.

### M0: Prove the foundation

- [ ] Save the current Thread network in Home Assistant, because the board will be erased.
- [ ] Build a minimal single-chip border router with v6.1.1 and with v5.5.7 in Docker.
- [ ] Record size, free memory after 1 hour, and time until Thread is ready.
- [ ] Test the address with credentials against the real Home Assistant.
- [ ] Run for 24 hours with one Thread device and record losses and restarts.

**Done when** the ESP-IDF version is chosen, the login method is confirmed, and at least 60 KB of memory stays free. If the login or memory check fails, stop and rethink sections 7 and 8.

### M1: Project skeleton

- [ ] Folder structure, pinned versions, licence headers.
- [ ] CI: build, tests, size limit, secret scan.
- [ ] Issue and pull request templates.

**Done when** a fresh clone builds with one command and CI is green.

### M2: Core firmware

- [ ] Final partition table, settings storage, Wi-Fi with reconnect.
- [ ] Setup over USB (Improv) and setup hotspot, the latter with Thread off.
- [ ] Create a Thread network with random credentials, or join an existing one.
- [ ] Button: 5 s for setup mode, 12 s for factory reset. LED states.

**Done when** an erased board can be set up without a command line and reconnects after power, Wi-Fi and router failures.

### M3: Updates

- [ ] Signing, update check, download, manual upload, self-test, rollback.

**Done when** all of these are shown on the real board: a good update works; wrong signature, damaged file and power loss during download change nothing; a firmware that crashes on purpose is undone.

This comes early so later milestones can be installed over the network.

### M4: API, login and Home Assistant border router

- [ ] Login, tokens, local API, OTBR endpoints, mock device.

**Done when** Home Assistant adds the router and a Matter-over-Thread device can be paired, every protected address refuses access without login, and the compatibility test passes.

### M5: Diagnostics

- [ ] Snapshot, rates, health rating, channel advisor, ping test, diagnostic file.

**Done when** the values match OpenThread's own counters, calculations are tested including counter overflow, and collecting them does not measurably increase packet loss.

### M6: Web interface

- [ ] All pages, first-run assistant, screenshots.

**Done when** someone who does not know Thread can answer "is my network healthy, and if not, why?", it works on a phone, and it stays below 60 KB.

### M7: MQTT

- [ ] Connection with optional TLS, discovery, availability, update entity.

**Done when** all entities appear in Home Assistant without configuration, survive restarts of broker and Home Assistant, and the topics are documented for other systems.

### M8: Home Assistant integration

- [ ] Discovery, setup, token renewal, entities, update entity, diagnostics download.

**Done when** its tests, hassfest and HACS validation pass, it runs in the real Home Assistant, and no entity appears twice together with MQTT.

### M9: First public release, v0.1.0

- [ ] Web flasher on GitHub Pages, manual, troubleshooting, list of tested boards.
- [ ] Security review of login, API and updates.
- [ ] 7 days of continuous operation without a crash.

**Done when** someone else installs it using only the README.

### After that

More boards, translations, TREL (Thread over Wi-Fi between border routers), and linking Thread devices to their names in Home Assistant. Version 1.0 needs 30 days of stable operation on at least three installations.

## 11. Hardware

| Board | Flash | Status |
|---|---|---|
| Seeed Studio XIAO ESP32-C6 | 4 MB | development board |
| Espressif ESP32-C6-DevKitC-1 | 8 MB | planned, needs a tester |
| Other ESP32-C6 boards, 4 MB or more | | should work, untested |

"Supported" means someone tested that release on that board.

There is one development board. A second ESP32-C6 as a test device would help from M5 on, because it can produce steady Thread traffic. A battery-powered button hardly sends anything.

## 12. Working method

- One milestone per branch of work, in small commits. Each commit builds.
- Tests on a PC first, then on the board. Never report a hardware check as passed unless it ran on hardware.
- Before M4 and M9, a separate review looks only at security.
- Versions follow [SemVer](https://semver.org). Firmware and integration share one version number.
- A release needs green CI, the device test and the owner's approval.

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
