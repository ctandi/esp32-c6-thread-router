# Questions about the ESP32-C6 Thread border router

## Can a single ESP32-C6 be a Thread border router?

Yes. That is what this firmware does: the board talks Thread on one side and reaches your home network over Wi-Fi on the other. It is a compromise, because the chip has only one radio for both. Espressif, the maker of the chip, rates this combination as ["supported but the performance is unstable"](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/coexist.html) and recommends two chips for border router products.

It suits a small network of sensors, buttons and lamps. Do not use it for locks, alarms or anything else that must never fail.

## Does it work with Home Assistant and Matter?

Home Assistant adds it with its built-in **OpenThread Border Router** integration. Matter devices that use Thread also need a Matter controller, such as Home Assistant's Matter integration: a border router only carries their messages. [How to connect it](manual.md#home-assistant).

So far it has only been used with a very small number of Thread devices.

## Do I need Home Assistant?

No. The router has its own web interface, sends its values over MQTT and has a documented local API, so other systems can read them.

## Why do messages get lost with one radio?

While the radio is busy with Wi-Fi, it cannot hear Thread. A message sent to the router in that moment is missed and has to be sent again. The router counts how often this happens and shows it, and offers a radio mode that gives Thread priority. How much that mode helps has not been measured yet. [More about the one radio](manual.md#one-radio-for-wi-fi-and-thread).

## Can I plug it into Home Assistant over USB instead?

That is in preparation. The board is then only the Thread radio, and Home Assistant's OpenThread Border Router app runs the network, so Wi-Fi no longer interrupts Thread. It has not yet been tested on a real board, so the web installer does not offer it. [More in the manual](manual.md#plugged-into-home-assistant-over-usb).

## How many devices can it handle?

That has not been measured. Expect a small network.

## Which ESP32-C6 boards work?

Any ESP32-C6 board with at least 4 MB of memory and a USB socket should work. Only the Seeed Studio XIAO ESP32-C6 has been tested; the others are experimental. See [the list of boards](boards.md). Chips without Wi-Fi, such as the ESP32-H2, cannot be used.

## Do I have to compile anything?

No. The [web installer](https://ctandi.github.io/esp32-c6-thread-router/) writes the firmware to the board from Chrome or Edge on a computer.

## How is this different from Espressif's example?

Espressif publishes border router examples for developers, who build them with its software tools. This project is meant to be used without doing that: it installs from the browser, has its own web interface with diagnostics, and installs signed updates over the network.

## Does it need the internet or an account?

No account and no cloud. The router only contacts GitHub to look for updates, and you can switch that off.

## Can it use Ethernet?

Not yet. It is planned.

## Who makes it, and can I trust it?

It is a small open source project. Claude, an AI model by Anthropic, wrote most of the code and text, and no independent security audit has taken place. All of the [source code is public](https://github.com/ctandi/esp32-c6-thread-router), under the Mozilla Public License 2.0.
