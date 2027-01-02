[中文](README.md) | English

# ESP32-P4 Mi Home Panel

**A Mi Home (Mijia) wall panel made from one ESP32-P4 dev board and its 5-inch touch screen.** Scan a QR code once with the Mi Home app and the panel talks to Xiaomi's cloud by itself: no PC, no Home Assistant, no gateway software.

<p align="center"><img src="docs/dashboard.png" width="640" alt="Device page: room list on the left, six device tiles on the right"></p>
<p align="center"><sub>Rendered on a PC by the real UI code with demo devices. Not a photo of the board. The UI is in Chinese only.</sub></p>

| Feature | How |
| --- | --- |
| **QR login** | The panel shows a QR code and you confirm it in the Mi Home app. No Xiaomi password is typed on the panel |
| **Homes, rooms, devices** | Reads your homes after login and filters devices by room |
| **Generated controls** | Builds switches, temperature and mode controls from each device's public MIoT spec: lights, plugs, fans, air conditioners, some TVs, sensors |
| **Read back after write** | After a tap it reads the device again and shows what the cloud reports, not what was sent |
| **Manual scenes** | Lists your manual scenes and runs one after a second confirmation |
| **Offline demo** | Six simulated devices to try the UI without a network; nothing real is controlled |

> **Status:** builds with ESP-IDF v5.5.3. Protocol encoding, the device catalogue, spec parsing, property handling and the UI click flow are covered by tests that run on a PC. **It has not been run on the board yet and has not been logged in to a real Mi Home account.** Treat it as a first test build, start with the offline demo, and please [report what you see](../../issues).

**Board site:** [flash this firmware from the browser (beta)](https://p4a.doit.am/en/flash/?app=mijia) · [project page](https://p4a.doit.am/en/apps/mijia/) · [wiring and tutorials](https://p4a.doit.am/en/docs/)

## Read this first

- **Unofficial.** Not affiliated with, endorsed by or supported by Xiaomi. "Mi Home" and "Mijia" are Xiaomi trademarks.
- **It uses the Mi Home app's client API**, not Xiaomi's IoT developer platform. The API can change or stop working at any time, and what Xiaomi does about such use of an account is up to Xiaomi. Use at your own risk; not for commercial products.
- **Mainland China accounts only.** When the session expires you scan again.
- **Credentials sit in unencrypted NVS.** The Wi-Fi password is saved; the Mi Home session stays in RAM unless you choose to remember it. Someone holding the board may be able to read them.

## Hardware

- **ESPP4-A dev board** (ESP32-P4 DevKit v1.1) with its 5-inch MIPI-DSI touch screen. Nothing to wire.
- A USB-C cable or 5 V supply.

Where to buy: [Doiting store](https://www.doiting.com/product/esp32-p4-development-board-with-espp4-a-module-dual-core-risc-v-dual-band-wi-fi-6-bluetooth-5-4-mipi/) (international) · [Taobao](https://item.taobao.com/item.htm?id=1095988190697) (China).

The module has 2.4 GHz and 5 GHz Wi-Fi built in. Other ESP32-P4 boards, including P4 + C6 designs, need their own board configuration.

## Install

**Flash a release:** download the firmware package from [Releases](../../releases) and follow the [flashing notes](docs/FLASH.md) inside it (Chinese).

**Build it:** you need ESP-IDF v5.5 or later (built here with v5.5.3).

```sh
git clone --recursive https://github.com/SmartArduino/esp32-p4-mijia-panel
cd esp32-p4-mijia-panel
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

On ESP32-P4 revision v3.x, flashing needs esptool 4.12.0 or later (`pip install -U esptool` inside the ESP-IDF environment). Flashing replaces the firmware already on the board.

## Limits

- Up to 16 homes, and per home 32 rooms, 64 devices and 32 manual scenes; up to 24 readable properties per device.
- Devices without a public spec, vendor-private properties, write-only functions and generic actions are not exposed.
- "Online" in the list is a snapshot from the last sync, not a live push.
- Not implemented: camera live view, IR remote, OTA, voice, brightness, an English UI.
- Zigbee and Bluetooth devices that reach the cloud through a Mi gateway still need that gateway.

## Tests

The PC tests need Linux or WSL with GCC, CMake, Ninja, zlib, libpng and Python 3. Run `idf.py build` once to fetch LVGL, then:

```sh
IDF_PATH=/path/to/esp-idf bash test/run.sh
```

They use hand-made fixed data and never log in to a real account. The last step drives the real LVGL UI code through the demo flow and regenerates the three images in `docs/`.

## Credits

- The idea comes from the Mi Home panel app of [KSDIY-F101](https://github.com/Kevincoooool/KSDIY-F101) (an Allwinner F101S3 board). This project was written independently on ESP-IDF and contains none of that project's code or firmware.
- Protocol fields were checked against the public [mijia-api](https://github.com/Do1e/mijia-api) and [hass-xiaomi-miot](https://github.com/al-one/hass-xiaomi-miot); none of their code is used.
- Device specs come from the public [miot-spec.org](https://miot-spec.org).

## Related

[ESPP4-A](https://github.com/SmartArduino/ESPP4-A) (board docs) · [esp32-p4-home-hub](https://github.com/SmartArduino/esp32-p4-home-hub) · [esp32-p4-ha-panel](https://github.com/SmartArduino/esp32-p4-ha-panel) · [esp32-p4-airscope](https://github.com/SmartArduino/esp32-p4-airscope) · [esp32-p4-music-player](https://github.com/SmartArduino/esp32-p4-music-player) · [xiaozhi-esp32-p4-a](https://github.com/SmartArduino/xiaozhi-esp32-p4-a) · [esp32-p4-live-voice](https://github.com/SmartArduino/esp32-p4-live-voice) (live conversation with the OpenAI Live API; unofficial, not run on the board yet) · [esp32-p4-cast](https://github.com/SmartArduino/esp32-p4-cast) (wireless display for phones, PCs, photos and music; it builds, not run on the board yet) · [esp32-p4-matter-panel](https://github.com/SmartArduino/esp32-p4-matter-panel) (Matter controller with a touch screen and QR scanner; it builds, not run on the board yet) · [tessera-deck](https://github.com/SmartArduino/tessera-deck/tree/espp4-a) (touch macro panel for a PC; it builds, not run on the board yet) · [tiny386](https://github.com/SmartArduino/tiny386/tree/espp4-a/esp/espp4a) · [esp32flight](https://github.com/SmartArduino/esp32flight/tree/espp4-a) · [draftling](https://github.com/SmartArduino/draftling/tree/espp4-a) · [esp32-usb-to-airprint](https://github.com/SmartArduino/esp32-usb-to-airprint/tree/espp4-a) · [esp32-p4-airscope-pro](https://github.com/SmartArduino/esp32-p4-airscope-pro) · [PXA](https://github.com/SmartArduino/pxa-workspace/blob/master/README.en.md) · [awesome-esp32-p4](https://github.com/SmartArduino/awesome-esp32-p4)

## License

Apache-2.0; third-party parts are listed in [NOTICE](NOTICE). The `p4_wireless` radio library is a proprietary prebuilt library for the ESPP4-A module only.
