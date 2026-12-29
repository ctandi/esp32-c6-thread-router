# ESP32-C6 Thread Border Router

Free, open source firmware that turns one ESP32-C6 board into a **Thread border router over Wi-Fi**, for Home Assistant, Matter and other smart home systems. You install it from your browser, without compiling anything, and get a web interface, diagnostics and signed updates.

> [!WARNING]
> **Beta.** An early test version, run on only one kind of board, for days rather than months. Do not rely on it for anything that must not fail. What is tested and what is not is listed in the notes of each [release](https://github.com/ctandi/esp32-c6-thread-router/releases).

**[Install from your browser](https://ctandi.github.io/esp32-c6-thread-router/)** · [Manual](docs/manual.md) · [Boards](docs/boards.md) · [Questions and answers](docs/faq.md) · [If something does not work](docs/troubleshooting.md)

![Web interface of the ESP32-C6 Thread border router: health of the Thread network, lost messages over the last day and the connected devices](docs/screenshots/overview.png)

*The web interface, shown with made-up sample data.*

## What is a Thread border router for?

Many new smart home devices, for example Matter sensors, buttons and lamps, use a radio network called **Thread**. Your home network does not speak Thread, so you need a translator between the two: a **Thread border router**.

This project makes that translator from a single inexpensive board that connects over Wi-Fi:

```text
Thread devices  <--Thread-->  ESP32-C6  <--Wi-Fi-->  Home network  <-->  Home Assistant
```

You also need a Matter controller such as Home Assistant to control Matter devices.

## What it does

- **Install from the browser:** connect the board by USB, click, enter your Wi-Fi. Nothing to compile.
- **Web interface:** see at a glance whether your Thread network is healthy, and why not.
- **Diagnostics:** packet loss, signal strength, connected devices, traffic and a network map.
- **Home Assistant:** works with the built-in OpenThread Border Router integration. Values and updates come through an optional integration from the Marketplace ([how to add it](docs/manual.md#2-diagnostics-and-updates-optional)) or through MQTT.
- **Other systems:** MQTT and a documented local API for openHAB, ioBroker, Node-RED and others.
- **Safe updates:** signed, installed over the network, and undone automatically if something goes wrong.
- **Local:** no account, no cloud, no tracking. The router only contacts GitHub to look for updates, and you can switch that off.

## In preparation: plugged into Home Assistant over USB

If your Home Assistant machine stands where Thread should be received, the board can also be **only the radio**, plugged in over USB. Wi-Fi then no longer interrupts Thread, and Home Assistant shows the same diagnostics pages in its sidebar.

It has been built and tested with a simulated board and a test Home Assistant, **but not yet on a real board**, so the web installer does not offer it yet. [How it will work](docs/manual.md#plugged-into-home-assistant-over-usb).

## Is one ESP32-C6 enough for a Thread border router?

It is a compromise, and you should know it before you start.

Over Wi-Fi, the ESP32-C6 has **one radio for both Wi-Fi and Thread**. While it uses Wi-Fi, it cannot hear Thread, so some messages get lost and have to be repeated. Espressif, the maker of the chip, rates this combination as "supported but the performance is unstable" and [recommends two chips](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/coexist.html) for border router products.

This project cannot remove that limit. What it does:

- **Reduce the loss:** keep its own Wi-Fi traffic low, choose a quiet channel, and give Thread priority when that helps.
- **Show it:** the web interface and Home Assistant display how often Wi-Fi got in the way. You can test which setting works best in your home.
- **Suggest improvements:** often one mains-powered Thread device, such as a smart plug, helps most, because it listens all the time and repeats messages.

**A good fit:** small networks, trying out Thread, sensors and buttons that send little data.

**Choose something else** for large networks or anything that must never fail, such as locks and alarms. A border router with a separate Thread radio or an Ethernet connection is the better choice. Ethernet support is planned.

## Which ESP32-C6 boards work?

Any ESP32-C6 board with at least 4 MB of memory and a USB socket should work. In the web installer you pick yours, so that the router uses the right pins for its status light.

Only the **Seeed Studio XIAO ESP32-C6** has been tested. All others are **experimental**: their pins come from the makers' documents, and nobody has run the firmware on them yet. **Any feedback is very welcome**, also a short "it just works": [report your board](https://github.com/ctandi/esp32-c6-thread-router/issues/new?template=board_report.yml).

<!-- boards:start -->
| Board | Status | Status light |
|---|---|---|
| [Seeed Studio XIAO ESP32-C6](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started/) | Tested | one colour |
| [Adafruit ESP32-C6 Feather](https://www.adafruit.com/product/5933) | Experimental | one colour |
| [DFRobot Beetle ESP32-C6](https://wiki.dfrobot.com/dfr1117/) | Experimental | one colour |
| [DFRobot FireBeetle 2 ESP32-C6](https://wiki.dfrobot.com/dfr1075/) | Experimental | one colour |
| [Elegoo ESP32-C6](https://github.com/ELEGOO-STEM/ELEGOO-ESP32) | Experimental | colour LED, shown in white |
| ESP32-C6 SuperMini | Experimental | not used |
| [Espressif ESP32-C6-DevKitC-1](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c6/esp32-c6-devkitc-1/user_guide.html) | Experimental | colour LED, shown in white |
| [Espressif ESP32-C6-DevKitM-1](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32c6/esp32-c6-devkitm-1/user_guide.html) | Experimental | colour LED, shown in white |
| [M5Stack NanoC6](https://docs.m5stack.com/en/core/M5NanoC6) | Experimental | one colour |
| [Olimex ESP32-C6-EVB](https://www.olimex.com/Products/IoT/ESP32-C6/ESP32-C6-EVB/open-source-hardware) | Experimental | one colour |
| [PCBCupid GLYPH C6](https://learn.pcbcupid.com/boards/glyph-c6/overview) | Experimental | one colour |
| [SparkFun Qwiic Pocket ESP32-C6](https://www.sparkfun.com/sparkfun-qwiic-pocket-development-board-esp32-c6.html) | Experimental | one colour |
| [SparkFun Thing Plus ESP32-C6](https://www.sparkfun.com/sparkfun-thing-plus-esp32-c6.html) | Experimental | colour LED, shown in white |
| [ThingPulse ePulse Feather C6](https://thingpulse.com/product/epulse-feather-low-power-esp32-c6/) | Experimental | not used |
| [Unexpected Maker TinyC6 and TinyC6[D]](https://unexpectedmaker.com/shop/tinyc6d) | Experimental | colour LED, shown in white |
| [Waveshare ESP32-C6-DEV-KIT-N8 or N16](https://docs.waveshare.com/ESP32-C6-DEV-KIT-N8) | Experimental | colour LED, shown in white |
| [Waveshare ESP32-C6-LCD-1.47](https://docs.waveshare.com/ESP32-C6-LCD-1.47) | Experimental | colour LED, shown in white |
| [Waveshare ESP32-C6-Zero](https://docs.waveshare.com/ESP32-C6-Zero) | Experimental | colour LED, shown in white |
| [WeAct Studio ESP32-C6 Mini](https://github.com/WeActStudio/WeActStudio.ESP32C6-MINI) | Experimental | colour LED, shown in white |
| Other ESP32-C6 board | Experimental | not used |
<!-- boards:end -->

Sources for each board, and the boards left out: [docs/boards.md](docs/boards.md).

## Made with AI

This project is developed with heavy use of AI. The project owner is not a professional software developer. They decide what is built. Claude, an AI model by Anthropic, wrote the plan, code and documentation of the first version, and ran its tests, including those on the board.

What that means for you:

- The code may contain mistakes that an experienced developer would have noticed.
- Automatic tests, checks on real hardware and public code reduce that risk. They do not remove it.
- No independent security audit has taken place. A second AI review looked for security faults, which is not the same.
- Reviews by people with experience in ESP-IDF, OpenThread or security are especially welcome.

## Contributing

Bug reports, tests on other boards, better explanations and code all help, and you do not need to be a developer. Start with [CONTRIBUTING.md](CONTRIBUTING.md). Please report security problems [privately](SECURITY.md).

## Licence

[Mozilla Public License 2.0](LICENSE). In short:

- You may use, change and sell this, also commercially.
- If you distribute a version with changes to our files, you must publish those changed files under the same licence.
- Your own separate files can stay under your own licence.

The licence text is what counts. Components by others keep their own licences.

This is an independent project. It is not affiliated with or certified by the Thread Group, the Connectivity Standards Alliance, Espressif or the Open Home Foundation. Product names belong to their owners. If you want to sell devices with this firmware, certification and legal requirements are your responsibility.
