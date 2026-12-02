# SmartMeter firmware for the ESP32-C3 (hardware v3.0)

Port of `sm-esp8266` V1.7 to the SmartMeter hardware v3.0 with a LOLIN C3 Mini v2.1.0
(ESP32-C3). The functionality is the same: P1 telegrams are read, published to the research
MQTT server every 20 s, and offered locally through the web dashboard, the P1 data server
(port 3141) and mDNS (`diy_smartmeter.local`).

## What changed

Firmware V2.1:

- New attribute `timestamp` in the MQTT payload: the Unix time (UTC, whole seconds) at which the
  P1 telegram was received, taken from NTP (`pool.ntp.org`, `time.google.com`). The attribute is
  omitted while the time is not synchronised yet.
- Messages with a `timestamp` are published with QoS 1, messages without with QoS 0.
- The MQTT client switched from PubSubClient to the ESP-IDF MQTT client (part of the esp32
  core; no extra library). It runs in its own task and reconnects every 60 s by itself.
  The unused subscription to the own topic is dropped.
- Firmware version bumped to V2.1.

## What changed compared to sm-esp8266

| Topic | sm-esp8266 (rev 2.1) | sm-esp32c3 (v3.0) |
|---|---|---|
| Board | WeMos D1 mini (lite) | LOLIN C3 Mini v2.1.0 |
| P1 input | UART0 after `Serial.swap()`, inverted by a transistor | UART1 RX on GPIO10, inverted by the UART (`invert = true`) |
| Debug/config output | Serial1 (TX only) | USB-C (USB CDC) |
| RGB led | D6/D1/D5, on/off | GPIO3/GPIO1/GPIO0 (red/green/blue), PWM, one colour at a time, red limited to 50 %; mirrored on the WS2812 of the board (GPIO7) |
| Factory reset | Button held during power-up | Board button (GPIO9) held **5 s while running**; GPIO9 low at power-up starts the ROM download mode |
| WiFi | Defaults | Power save (modem sleep) on, 802.11b rates off (station and configuration portal) |
| Signature | `2019-ETI-EMON-V01-<chip id>-<flash id>` | `2026-MNEXT-EMON-V02-<MAC[0..2]>-<MAC[3..5]>` (station MAC address) |
| MQTT payload | `{"datagram":{"p1":…,"signature":…,"s0":{…},"s1":{…}}}` (s0/s1 always 0) | `{"datagram":{"signature":…,"timestamp":…,"p1":…}}` |
| Event log | none (debug prints only) | ring buffer of the last 40 events (debug/info/warning/error), on USB serial and `GET /logging` |
| Start-up | `delay(2000)` for the serial swap | none; the MCP130/MCP120 supervisor holds the chip in reset until the buffer capacitor is charged |

The WiFi settings follow the power budget of the hardware design: the P1 port supplies at
most 250 mA and the buffer capacitor only bridges short transmit bursts, so long 802.11b
frames are avoided and the led draws at most ~6 mA on average.

The receiving side only needs `datagram.signature` and `datagram.p1` (`datagram.timestamp` is optional) (as in
`Software/Example_Emon2Influx.py` with `Software/mqtt.py`); new attributes can be added to `datagram` later.

## Pins (LOLIN C3 Mini on SmartMeter v3.0)

| GPIO | Function |
|---|---|
| 10 | P1 data (RXD), inverted |
| 3 / 1 / 0 | RGB led red / green / blue, low = on |
| 7 | WS2812 on the board (mirror of the RGB led) |
| 9 | Board button: factory reset (hold 5 s) |
| EN | Supervisor MCP130-300 / MCP120-300 |

## Local web API

| Endpoint | Content |
|---|---|
| `GET /` | Dashboard |
| `GET /data` | Measurement series and DSMR version/timestamp (JSON) |
| `GET /logging` | Event log (JSON), oldest first; optional `?level=debug\|info\|warning\|error` as minimum level (400 on an unknown level) |
| TCP port 3141 | Raw P1 telegrams |

Example `GET /logging?level=warning`:

```json
{ "uptime_ms": 3605120, "total": 12, "dropped": 0,
  "entries": [
    { "uptime_ms": 61200, "level": "warning", "message": "No P1 telegram for 60 s (cable, baudrate 115200?)" },
    { "uptime_ms": 3600011, "level": "error", "message": "MQTT error type 1, code 5, retry in 60 s" } ] }
```

Logged events: start-up with reset reason (brown-out = warning, crash/watchdog = error),
WiFi connected/lost/reconnected with RSSI, MQTT connected/disconnected/error (with error details)
and failed publishes, P1 silence (>60 s) and recovery, truncated or incomplete telegrams,
configuration file/LittleFS errors, mDNS failure and factory reset. The log lives in RAM
(40 × 96 characters) and is lost on a restart; `total`/`dropped` show how many events did
not fit. The log contains no passwords. The FSM trace (`DEBUG_PRINTF`) stays on the serial
output only.

## Building

Arduino IDE:

1. Install the **esp32** boards by Espressif, version **3.x**.
2. Select the board **LOLIN C3 Mini** (USB CDC On Boot is Enabled by default). The
   partition table comes from `partitions.csv` in the sketch folder (see below); the
   board menu has no Minimal SPIFFS option. The IDE still checks the size against the
   default 1.25 MB app partition.
3. Install the libraries WiFiManager (tzapu), ArduinoJson (7.x). The MQTT client is part of the esp32 core.
4. Compile and upload over USB-C. If the board is not detected, hold the button (GPIO9),
   press RST, release the button and upload again.

Arduino CLI:

```
arduino-cli core install esp32:esp32
arduino-cli lib install WiFiManager ArduinoJson
arduino-cli compile --fqbn esp32:esp32:lolin_c3_mini --build-property upload.maximum_size=1966080 -e Firmware/sm-esp32c3
```

PlatformIO: see `platformio.ini.example` (uses the pioarduino platform for Arduino core 3.x).

### Partition scheme (prepared for OTA updates)

All kits use the **Minimal SPIFFS** partition table, as `partitions.csv` in the sketch
folder (a copy of the core's `min_spiffs.csv`; the core uses a `partitions.csv` next to
the sketch automatically):

| Partition | Size | Use |
|---|---|---|
| nvs | 20 KB | WiFi credentials (WiFiManager) |
| otadata | 8 KB | Which app partition boots |
| app0 / app1 | 2 × 1.875 MB | Running firmware and OTA update slot |
| spiffs | 128 KB | LittleFS with `config.json` |
| coredump | 64 KB | Crash dump |

The default 4 MB table has app partitions of only 1.25 MB, which this firmware (estimated
~1.0-1.1 MB) would nearly fill once an OTA client with TLS is added. The partition table
cannot be changed over the air, so it must be right at the first USB flash. Changing it
later means a USB flash per kit and formats LittleFS (the MQTT settings are lost; WiFi
credentials in nvs stay).

OTA itself is not implemented yet.

## First use

1. Power the kit over USB-C (recommended for the first configuration).
2. Connect to the WiFi network **ETI EMON config** and enter the WiFi and MQTT settings.
3. Note the EMON ID shown on the page (`2026-MNEXT-EMON-V02-…`); it is also printed on the
   USB serial output at start-up.

## Web flasher

The folder `webflash/` holds an esp-web-tools page (`index.html`) and `manifest.json`.

1. Run `./build.sh` (needs `arduino-cli`). It installs the esp32 core and libraries,
   compiles with the Minimal SPIFFS partition table and copies the merged image
   (bootloader + partition table + application, offset 0) to
   `webflash/sm-esp32c3.merged.bin`.
2. Serve the folder: `python3 -m http.server 8000 --directory webflash`.
3. Open http://localhost:8000 in Chrome or Edge and click **Install**. Web Serial only
   works on `https://` or `localhost`.

Without hosting: open https://espressif.github.io/esptool-js/, connect, and write
`sm-esp32c3.merged.bin` at address `0x0`.

`webflash/sm-esp32c3.app.bin` is the application only, for a future OTA update.
