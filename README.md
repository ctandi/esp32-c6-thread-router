# ESP32-C6 Thread Router

Turn one small ESP32-C6 board into a Thread border router for your smart home, with a clear web interface, real diagnostics and safe updates.

> [!WARNING]
> **Beta.** An early test version, tried on one board for hours, not weeks. Do not rely on it for anything that must not fail. What is tested and what is not is listed in the [release notes](docs/releases/0.1.0-beta.1.md).

**[Install from your browser](https://ctandi.github.io/esp32-c6-thread-router/)** · [Manual](docs/manual.md) · [If something does not work](docs/troubleshooting.md)

![The overview page of the web interface: health of the Thread network, lost messages over the last day and the connected devices](docs/screenshots/overview.png)

*The web interface, shown with made-up sample data.*

## What is this for?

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

## Is one chip enough?

It is a compromise, and you should know it before you start.

The ESP32-C6 has **one radio for both Wi-Fi and Thread**. While it uses Wi-Fi, it cannot hear Thread, so some messages get lost and have to be repeated. Espressif, the maker of the chip, rates this combination as "supported but the performance is unstable" and [recommends two chips](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-guides/coexist.html) for border router products.

This project cannot remove that limit. What it does:

- **Reduce the loss:** keep its own Wi-Fi traffic low, choose a quiet channel, and give Thread priority when that helps.
- **Show it:** the web interface and Home Assistant display how often Wi-Fi got in the way. You can test which setting works best in your home.
- **Suggest improvements:** often one mains-powered Thread device, such as a smart plug, helps most, because it listens all the time and repeats messages.

**A good fit:** small networks, trying out Thread, sensors and buttons that send little data.

**Choose something else** for large networks or anything that must never fail, such as locks and alarms. A border router with a separate Thread radio or an Ethernet connection is the better choice. Ethernet support is planned.

## Hardware

An ESP32-C6 board with at least 4 MB of flash memory. Development happens on the **Seeed Studio XIAO ESP32-C6**. Other boards will be listed once someone has tested them.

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
