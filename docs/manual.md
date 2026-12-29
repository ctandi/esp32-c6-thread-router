# Manual

For version 0.1.0-beta.3. This is a test version.

- [Install](#install)
- [First start](#first-start)
- [Button and light](#button-and-light)
- [The web pages](#the-web-pages)
- [Home Assistant](#home-assistant)
- [MQTT](#mqtt)
- [Other programs](#other-programs)
- [Updates](#updates)
- [One radio for Wi-Fi and Thread](#one-radio-for-wi-fi-and-thread)
- [Keeping it safe](#keeping-it-safe)

## Install

Use the [web installer](https://ctandi.github.io/esp32-c6-thread-router/). You need Chrome or Edge on a computer, an ESP32-C6 board with at least 4 MB of flash and a USB cable that carries data.

First choose your board from the list, so that the router uses the right pins for its status light. See the [list of boards](boards.md). If yours is missing, choose **Other or unknown board**: the router then drives no pins. A XIAO must be chosen by name, otherwise its antenna does not work properly. You can change the board later under Settings.

Only the Seeed Studio XIAO ESP32-C6 has been tested. The others are experimental: [please tell us how it went](https://github.com/ctandi/esp32-c6-thread-router/issues/new?template=board_report.yml).

On a board with two USB sockets, use the one for the chip itself, usually labelled "USB", not "UART".

The installer asks whether to erase the board:

- **Tick "Erase device"** on a new board or to start from scratch. This removes everything, including the admin password and the Thread network. Thread devices then have to be paired again.
- **Leave it empty** to update or repair a router. Its settings and Thread network stay.

After erasing, enter your Wi-Fi name and password. It has to be a 2.4 GHz network. After that the board only needs power.

## First start

1. Open the address the installer shows. Later you can also use `http://thread-router-XXXX.local`, where `XXXX` is specific to your board.
2. Set an admin password with at least 8 characters. This is only possible during the **first 30 minutes** after the board started. If you are too late, unplug it, plug it in again and reload the page.
3. Create a new Thread network, or join the one you already have by pasting its dataset. Home Assistant shows the dataset under Settings, Devices & services, Thread.

**Without the installer's Wi-Fi step:** a board that knows no Wi-Fi opens its own hotspot called `ThreadRouter-XXXX` for 10 minutes. Connect to it with a phone and the setup page appears. The hotspot has no password, so anyone nearby could listen while you type your Wi-Fi password. Setup over USB is safer. Thread is off while the hotspot runs.

## Button and light

The button is the one labelled BOOT.

| Hold the button for | What happens when you let go |
|---|---|
| less than 5 seconds | nothing |
| 5 seconds (light blinks fast) | the board restarts with the setup hotspot, for a new Wi-Fi |
| 12 seconds (light stays on) | factory reset: all settings, passwords and the Thread network are erased; the chosen board is kept |

| Light | Meaning |
|---|---|
| short flash every 10 seconds | running |
| slow blinking, once every 2 seconds | connecting to Wi-Fi |
| blinking twice a second | setup hotspot |
| on all the time | installing an update |

Colour LEDs show the same patterns in dim white. Which boards have a light the router uses is shown in the [list of boards](boards.md).

## The web pages

| Page | What you see or do |
|---|---|
| Overview | whether all is well, why not, lost messages over 24 hours, the shared radio |
| Devices | devices this router talks to directly, with signal strength, and registered names |
| Network map | the Thread routers and their links |
| Thread network | create, join or leave a network, address for Home Assistant, channel advisor |
| Diagnostics | radio test, all values, recent events, diagnostic file for bug reports |
| Updates | check, install, install from a file |
| Settings | name, board, antenna, radio mode, MQTT, password, Wi-Fi, factory reset |

"Lost messages" counts messages the router sent that never arrived. Messages it could not hear at all cannot be counted.

## Home Assistant

There are two parts. The first lets Home Assistant use your Thread network, but it shows **no values and no updates** of the router. For those, add **one** of these: the router's own integration (part 2) or [MQTT](#mqtt). The integration is optional. MQTT shows the same values and offers updates too.

### 1. The border router itself

This uses Home Assistant's own integration, so Thread and Matter work as usual.

1. On the router, open **Thread network** and press **Create address**. Copy the address. It contains a password and is shown only once.
2. In Home Assistant open Settings, Devices & services, **Add integration**, "OpenThread Border Router".
3. Paste the address.

If the router has no network yet, Home Assistant gives it your preferred Thread network, or creates one. To pair Matter devices with a phone, the network has to be Home Assistant's preferred network, and the phone needs its keys (Home Assistant companion app, "Sync Thread credentials").

### 2. Diagnostics and updates (optional)

The integration is installed through the Marketplace, which is built into Home Assistant 2026.11 and newer. Nothing is copied by hand, and the Marketplace tells you about new versions.

[![Open your Home Assistant instance and show this repository in the Marketplace.](https://my.home-assistant.io/badges/hacs_repository.svg)](https://my.home-assistant.io/redirect/hacs_repository/?owner=ctandi&repository=esp32-c6-thread-router&category=integration)

Press the button above, or do it step by step:

1. Open Settings, **Marketplace**. The first time, read and accept the warning.
2. Press **Add from link** at the top right, enter `https://github.com/ctandi/esp32-c6-thread-router` and press **Add**. If asked for the type, choose **Integration**. If asked to connect GitHub, follow the steps shown.
3. While the project has only beta versions: open the menu on the repository's page and choose **Include pre-releases**. Without this, Home Assistant offers an "update" after every change to the source code, shown as a string of letters and numbers.
4. Press **Install**. Restart Home Assistant if it asks, under Settings, System, Repairs.
5. Open Settings, Devices & services. The router appears under **Discovered**. If it does not, choose **Add integration**, "ESP Thread Router", then **Router in my Wi-Fi**, and enter the router's address.
6. Enter the router's admin password. Home Assistant uses it once to create its own access key and does not keep it.

On an older Home Assistant, add the repository to [HACS](https://hacs.xyz) as a custom repository of the type "Integration".

The values are in the [list of values](entities.md). Most are marked as diagnostic values.

## MQTT

For openHAB, ioBroker, Node-RED and others, and for Home Assistant if you do not want the integration above.

Open **Settings**, MQTT: switch it on and enter the broker address, for example `mqtt://192.168.1.10:1883`, and user name and password. Use `mqtts://` for an encrypted connection; for a broker with its own certificate authority, paste that certificate.

| Topic | Content |
|---|---|
| `esp-thread-router/<id>/availability` | `online` or `offline` |
| `esp-thread-router/<id>/state` | all values as JSON, keys as in the [list of values](entities.md) |
| `esp-thread-router/<id>/update` | installed and newest version |
| `esp-thread-router/<id>/update/install` | send `install` to start an update |

Home Assistant finds these by itself. Once the integration above is set up, the router stops announcing itself to Home Assistant over MQTT, so nothing shows up twice. The topics above stay filled for other programs.

If you remove the integration and want Home Assistant to use MQTT again, also press **Remove access** on the router under Settings, "Home Assistant integration". To have both at once, switch on "Announce to Home Assistant even though the integration is set up" in the MQTT settings.

## Other programs

The router has a local web API, described in [this file](api.yaml). Changes need the admin session. Reading values also works with an access token.

## Updates

The router looks for a new version once a day and tells you. It installs nothing by itself unless you switch that on under Updates. It only accepts firmware signed with the project's key.

After an update the router tests itself. If the new version crashes, or within 10 minutes does not manage to connect to Wi-Fi, serve its web page and rejoin the Thread network, it goes back to the previous version. That also happens if your home network is down just then; install the update again later.

You can also install a signed firmware file by hand on the Updates page. Downloading runs slowly on purpose, so that Thread keeps working.

If you [build the firmware yourself](../CONTRIBUTING.md#build-it-yourself), it is signed with your own key and accepts only your own updates.

## One radio for Wi-Fi and Thread

The chip can listen to Wi-Fi or to Thread, not both at once. Some Thread messages get lost and are repeated. Battery devices notice this most.

What helps:

- **A powered Thread device nearby**, such as a smart plug. It listens all the time and passes messages on.
- **A quiet channel.** Use the channel advisor on the Thread network page. While it measures, the Wi-Fi connection usually drops, mostly for a second or two, sometimes for half a minute. The page fetches the result afterwards.
- **A good Wi-Fi signal.** Weak Wi-Fi takes longer to send, which blocks Thread for longer.
- **Radio mode** (Settings). *Balanced* is the default. *Prefer Thread* gives Thread priority and makes the web page and updates slower. *Automatic* switches between them and is experimental.
- **Radio test** (Diagnostics). Pings one powered device in both modes for about 20 minutes and shows which lost less in your home.

How much the modes differ has not been measured yet.

The percentages and the health rating look at the last five minutes. The first two minutes after a start are left out, because Wi-Fi is then busy connecting and cuts off much of what Thread sends.

With hardly any Thread traffic, for example before you have added a device, it cannot judge how much gets lost and only checks the rest.

## Keeping it safe

- The web page is not encrypted (plain `http`). Use it only in your own home network, and never make it reachable from the internet.
- The Thread dataset contains the key of your network. Treat it like a password.
- Changing the admin password does not remove the access keys you created for Home Assistant. Remove them on the Thread network and Settings pages.
- Forgot the admin password? Hold the button for 12 seconds. This erases everything, including the Thread network. Save the dataset first if you still can.
- The diagnostic file contains no passwords, keys, tokens or Wi-Fi name. Look through it before you post it anyway.
