# Third-party licenses

This repository is licensed under the [Apache License 2.0](LICENSE) (see also [NOTICE](NOTICE)).
This list names the licenses of everything it contains, links against or loads at runtime.
Versions are those used for the firmware build (`firmware/sm-esp32c3/build.sh`).

## Linked into the firmware binaries (distributed in releases)

| Component | Version | License | Remarks |
|---|---|---|---|
| Arduino core for ESP32 (`arduino-esp32`): WiFi, WebServer, ESPmDNS and other libraries | 3.3.12 | LGPL-2.1-or-later | See "LGPL obligations" below. The LittleFS wrapper is Apache-2.0. |
| ESP-IDF (inside the core, precompiled libraries): FreeRTOS, drivers, lwIP, mbedTLS, newlib and others | as shipped with core 3.3.12 | Mostly Apache-2.0; also BSD and MIT parts | Per-component licenses are in the ESP-IDF source tree of that version. |
| [WiFiManager](https://github.com/tzapu/WiFiManager) (tzapu) | 2.0.17 | MIT | |
| [ArduinoJson](https://arduinojson.org) (Benoit Blanchon) | 7.4.3 | MIT | |
| [PubSubClient](https://github.com/knolleary/pubsubclient) (Nicholas O'Leary) | 2.8 | MIT | Planned to be replaced for QoS 1 support. |
| SmartMeter_DIY firmware (Avans Hogeschool Lectoraat Smart Energy, original by D. Kroeske, 2019) | n/a | MIT | `firmware/sm-esp32c3/sm-esp32c3.ino` and `MqttSendlab.h` keep their MIT header. |

## Loaded at runtime by the web flasher

| Component | Version | License | Remarks |
|---|---|---|---|
| [esp-web-tools](https://github.com/esphome/esp-web-tools) | 10.0.1 | Apache-2.0 | Loaded from unpkg.com by `firmware/sm-esp32c3/webflash/index.html`. Confirm the license in the published package when the flasher moves to GitHub Pages. |

## Hardware

| Component | License | Remarks |
|---|---|---|
| KiCad standard footprint libraries (resistor, diode, TO-92/126/220, RJ12 footprints in the board) | CC-BY-SA 4.0 with the KiCad libraries exception | The exception allows using the footprints in a design without applying share-alike to the design. |
| Footprints `SmartMeter:CP_Radial_D16.0mm_P7.50mm_Lying` and `SmartMeter:LOLIN_C3_Mini` | Apache-2.0 | Own work in this repository. |
| LOLIN C3 Mini (the module, not part of this repository) | n/a | Bought part; pin and size data only were used. |

## Build and development tools (not distributed)

| Tool | License |
|---|---|
| arduino-cli | GPL-3.0 |
| KiCad 7 | GPL-3.0 |
| esptool | GPL-2.0-or-later |
| Python 3 and the scripts' standard-library modules | PSF-2.0 |

Output produced with these tools (firmware images, Gerbers, PDFs) is not covered by the tools' licenses.

## LGPL obligations (firmware binaries)

The firmware images in releases and in the web flasher contain code from `arduino-esp32`, which is LGPL-2.1-or-later.
To meet the license:

- The complete corresponding source is public in this repository, together with the exact core and library versions in `build.sh`,
  so anyone can rebuild and relink the firmware with a modified core.
- Every release includes the text of the LGPL-2.1 and a pointer to this file and to the core's source (to be added by the release pipeline).

## Keeping this list current

Update this file when a dependency is added, removed or upgraded to a version with a different license. New dependencies must have
a license that is compatible with Apache-2.0 for anything that ends up in the firmware binary (no GPL or AGPL).
