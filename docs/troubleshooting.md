# If something does not work

## The installer finds no port

- Use Chrome or Edge on a computer.
- Try another USB cable. Many cables only charge.
- Hold the BOOT button while plugging the board in, then try again.
- On Linux your user may need permission for the port: `sudo usermod -aG dialout $USER`, then log in again.

## The Wi-Fi setup fails

- On a board with two USB sockets, use the one for the chip itself, usually labelled "USB", not "UART".
- Check the password. The network has to be 2.4 GHz.
- Networks that need a user name (company or university Wi-Fi) do not work.
- Move the board closer to your home router.

If the router finds no network at all, for example right after installing: unplug the board, wait a few seconds and plug it in again. The radio can stay stuck through a reset over USB; only removing power is sure to clear it.

## The status light does nothing

- Check the board under Settings. After changing it, restart the router.
- Not every board has a light the router can use, see the [list of boards](boards.md).
- A running router flashes only once every 10 seconds, very briefly.
- The boards other than the XIAO are experimental. If the right board is chosen and the light stays dark, [please report it](https://github.com/ctandi/esp32-c6-thread-router/issues/new?template=board_report.yml).

## Weak Wi-Fi on a XIAO

Check that Settings says **Seeed Studio XIAO ESP32-C6**. As "other board" the router does not switch on the antenna.

## The web page does not open

- Use the IP address instead of the `.local` name. Your home router lists it.
- The light shows the state, see [Button and light](manual.md#button-and-light).
- The page only answers to its own address. If you reach it under another name, enter that name under Settings, "Additional address name".

## "Please log in" again and again

Sessions end when the router restarts and after some time without use. After five wrong passwords the router makes you wait, longer each time.

## Home Assistant cannot add the border router

- Paste the whole address including the part before `@`.
- If you pressed "Create address" again, the old address stopped working.
- Home Assistant and the router have to be in the same network.

## Thread devices are unreliable

See [One radio for Wi-Fi and Thread](manual.md#one-radio-for-wi-fi-and-thread). If "Interrupted by own Wi-Fi" is high, the chip is the limit. A powered Thread device close to the weak device usually helps more than any setting.

## An update failed

The router keeps the old version. The Updates page and the event list on the Diagnostics page say why.

If the update seemed to work but the old version is back about 10 minutes later, the new one did not pass its self-test. The most common harmless reason is that your Wi-Fi was not available during those 10 minutes. Check your home network and install the update again.

## Over USB: the values are unavailable

USB mode is [in preparation](manual.md#plugged-into-home-assistant-over-usb).

- Open Settings, Apps, OpenThread Border Router. If it is stopped, press **Start**. After unplugging the board you may have to do this by hand.
- Check that the board is plugged in, with a cable that carries data.
- Look at the app's log for messages about the radio.
- Update the app if the page says it is too old.

## Report a problem

Download the diagnostic file on the Diagnostics page (over USB: under Settings, Devices & services, ESP Thread Router, the three dots, Download diagnostics) and [open an issue](https://github.com/ctandi/esp32-c6-thread-router/issues). Say which board you use.
