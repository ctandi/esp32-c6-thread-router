# Boards

<!-- Generated from shared/boards.yaml by tools/generate_boards.py. Do not edit. -->

Every board here has an ESP32-C6 chip and at least 4 MB of memory. All of them get the same
firmware. The web installer additionally writes down which board you picked, so that the
router uses the right pins for its light.

The same boards are meant to work [plugged into Home Assistant over USB](manual.md#plugged-into-home-assistant-over-usb),
which is in preparation. That needs a USB socket connected to the chip itself, not only to a serial adapter.

**Tested** means this firmware has run on that board. **Experimental** means the pins were
taken from the maker's documents, but nobody has reported a test yet.

**Tried one? [Please tell us how it went](https://github.com/ctandi/esp32-c6-thread-router/issues/new?template=board_report.yml)**, also if everything just works.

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

The BOOT button works the same on all of them. Boards with a separate antenna socket use
their built-in antenna, except the XIAO, where you can choose in the settings.

## Where the pin information comes from

### Seeed Studio XIAO ESP32-C6

- <https://wiki.seeedstudio.com/xiao_esp32c6_getting_started/>
- <https://files.seeedstudio.com/wiki/SeeedStudio-XIAO-ESP32C6/XIAO_ESP32_C6_v1.0_SCH_260114.pdf>

### Adafruit ESP32-C6 Feather

The red light is used, not the colour one.

- <https://github.com/adafruit/Adafruit-ESP32-C6-Feather-PCB>
- <https://github.com/zephyrproject-rtos/zephyr/blob/main/boards/adafruit/feather_esp32c6/adafruit_feather_esp32c6_hpcore.dts>

### DFRobot Beetle ESP32-C6

- <https://dfimg.dfrobot.com/wiki/19405/DFR1117_beetle-esp32-c6_schematics_V1.1.zip>
- <https://github.com/espressif/arduino-esp32/blob/master/variants/dfrobot_beetle_esp32c6/pins_arduino.h>

### DFRobot FireBeetle 2 ESP32-C6

- <https://dfimg.dfrobot.com/wiki/20576/DFR1075_firebeetle-esp32-c6-microcontroller_schematics_v1.zip>
- <https://github.com/espressif/arduino-esp32/blob/master/variants/dfrobot_firebeetle2_esp32c6/pins_arduino.h>

### Elegoo ESP32-C6

- <https://github.com/ELEGOO-STEM/ELEGOO-ESP32/blob/main/doc/ESP32C6.pdf>
- <https://github.com/espressif/arduino-esp32/blob/master/variants/elegoo_esp32c6/pins_arduino.h>

### ESP32-C6 SuperMini

Several makers sell boards under this name and they differ, so the light is not used.

- <https://github.com/espressif/arduino-esp32/blob/master/variants/makergo_c6_supermini/pins_arduino.h>

### Espressif ESP32-C6-DevKitC-1

Use the USB socket labelled "USB", not the one labelled "UART".

- <https://dl.espressif.com/dl/schematics/esp32-c6-devkitc-1-schematics_v1.4.pdf>
- <https://github.com/zephyrproject-rtos/zephyr/blob/main/boards/espressif/esp32c6_devkitc/esp32c6_devkitc_hpcore.dts>

### Espressif ESP32-C6-DevKitM-1

Use the USB socket labelled "USB", not the one labelled "UART".

- <https://dl.espressif.com/dl/schematics/esp32-c6-devkitm-1-schematics.pdf>

### M5Stack NanoC6

- <https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/505/Sch_M5NanoC6_v0.0.1.pdf>
- <https://github.com/zephyrproject-rtos/zephyr/blob/main/boards/m5stack/m5stack_nanoc6/m5stack_nanoc6_hpcore.dts>

### Olimex ESP32-C6-EVB

The relays are not used.

- <https://github.com/OLIMEX/ESP32-C6-EVB/blob/main/HARDWARE/Hardware-revision-A/ESP32-C6-EVB_Rev_A.pdf>
- <https://github.com/espressif/arduino-esp32/blob/master/variants/esp32c6-evb/pins_arduino.h>

### PCBCupid GLYPH C6

- <https://files.pcbcupid.com/Documentation/Boards/glyph_c6/Glyph-C6-Schematic.pdf>

### SparkFun Qwiic Pocket ESP32-C6

- <https://github.com/sparkfun/SparkFun_Qwiic_Pocket_Dev_Board_ESP32_C6/blob/main/Hardware/Qwiic_Pocket_Dev_ESP32_C6.sch>
- <https://github.com/espressif/arduino-esp32/blob/master/variants/sparkfun_esp32c6_qwiic_pocket/pins_arduino.h>

### SparkFun Thing Plus ESP32-C6

- <https://github.com/sparkfun/SparkFun_Thing_Plus_ESP32_C6/blob/main/Hardware/Thing_Plus_ESP32_C6.sch>
- <https://github.com/espressif/arduino-esp32/blob/master/variants/sparkfun_esp32c6_thing_plus/pins_arduino.h>

### ThingPulse ePulse Feather C6

This board has no status light.

- <https://github.com/ThingPulse/thingpulse-devices/blob/master/epulse-feather-c6/Schematic-ePulse-Feather-C6.pdf>

### Unexpected Maker TinyC6 and TinyC6[D]

- <https://github.com/UnexpectedMaker/esp32c6/blob/main/TinyC6/TinyC6_Schematic_P1.pdf>
- <https://github.com/UnexpectedMaker/um-series-d/blob/main/schematics/schematic-tinyc6-p1.pdf>

### Waveshare ESP32-C6-DEV-KIT-N8 or N16

This board shows up as two serial ports. Choose "USB JTAG/serial debug unit".

- <https://files.waveshare.com/wiki/ESP32-C6-DEV-KIT-N8/ESP32-C6-DEV-KIT-N8-Schematic.pdf>

### Waveshare ESP32-C6-LCD-1.47

The screen is not used.

- <https://files.waveshare.com/wiki/ESP32-C6-LCD-1.47/ESP32-C6-LCD-1.47_schemetics.pdf>
- <https://github.com/zephyrproject-rtos/zephyr/blob/main/boards/waveshare/esp32c6_lcd_1_47/esp32c6_lcd_1_47_hpcore.dts>

### Waveshare ESP32-C6-Zero

- <https://files.waveshare.com/wiki/ESP32-C6-Zero/ESP32-C6-Zero.pdf>
- <https://github.com/espressif/arduino-esp32/blob/master/variants/waveshare_esp32_c6_zero/pins_arduino.h>

### WeAct Studio ESP32-C6 Mini

- <https://github.com/WeActStudio/WeActStudio.ESP32C6-MINI>
- <https://github.com/zephyrproject-rtos/zephyr/blob/main/boards/weact/esp32c6_mini/weact_esp32c6_mini_hpcore.dts>

## Boards that are not listed, and why

You can still try one as **Other or unknown board**: the router then drives no pins.
That needs at least 4 MB of memory and a USB socket connected to the chip or to a
serial adapter on the board.

| Board | Why it is not listed |
|---|---|
| Soldered NULA Mini ESP32-C6 | Its USB socket goes through a separate serial chip, which the Wi-Fi setup over USB does not use. |
| LilyGO T7-C6 | Not checked yet. |
| Waveshare ESP32-C6-Pico | Not checked yet. |
| WeAct Studio ESP32-C6-A | Not checked yet. |
| Canipulator, Cezerio boards, IoXESP32C6, PandaByte XC6 | Not checked yet. |
