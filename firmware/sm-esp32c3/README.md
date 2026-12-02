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
| Status led | external RGB led on D6/D1/D5, on/off | WS2812 of the board (GPIO7) only, one colour at a time at low brightness; no external led |
| Factory reset | Button held during power-up | Board button (GPIO9) held **5 s while running**; GPIO9 low at power-up starts the ROM download mode |
| WiFi | Defaults | Power save (modem sleep) on, 802.11b rates off (station and configuration portal) |
| Signature | `2019-ETI-EMON-V01-<chip id>-<flash id>` | `2026-MNEXT-EMON-V02-<MAC[0..2]>-<MAC[3..5]>` (station MAC address) |
| MQTT payload | `{"datagram":{"p1":…,"signature":…,"s0":{…},"s1":{…}}}` (s0/s1 always 0) | `{"datagram":{"signature":…,"timestamp":…,"p1":…}}` |
| Event log | none (debug prints only) | ring buffer of the last 40 events (debug/info/warning/error), on USB serial and `GET /logging` |
| Start-up | `delay(2000)` for the serial swap | none; the MCP130/MCP120 supervisor holds the chip in reset until the buffer capacitor is charged |

The WiFi settings follow the power budget of the hardware design: the P1 port supplies at
most 250 mA and the buffer capacitor only bridges short transmit bursts, so long 802.11b
frames are avoided and the status led is kept at low brightness (see [Status led](#status-led)).

The receiving side only needs `datagram.signature` and `datagram.p1` (`datagram.timestamp` is optional) (as in
`Software/Example_Emon2Influx.py` with `Software/mqtt.py`); new attributes can be added to `datagram` later.

## Status led

All states (start, idle, MQTT, flash per telegram, errors, config portal, factory reset) are shown on the
WS2812 of the board only; GPIO3/1/0 are unused. One colour is on at a time at `ONBOARD_LED_LEVEL` (32 of
255, about 2.5 mA estimated from ~20 mA per channel at full level), so the average current stays far
below the 250 mA of the P1 port.

Still to verify on hardware (not done yet):

- [ ] Measured average current with the led in each colour (value: _tbd_ mA).
- [ ] Colours clearly distinguishable through enclosure v4.6; raise or lower `ONBOARD_LED_LEVEL` if not.

## Pins (LOLIN C3 Mini on SmartMeter v3.0)

| GPIO | Function |
|---|---|
| 10 | P1 data (RXD), inverted |
| 7 | WS2812 on the board (status led) |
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

## Web flasher and releases

Pages URL: https://avanseti.github.io/p1-meter-v3/ (to be confirmed after enabling Pages:
Settings → Pages → Source: GitHub Actions).

The page installs the newest stable release from Chrome or Edge (desktop) or Chrome on Android
over USB-C. It shows the version, hardware revisions (v3.0 and v3.1), the bootloader fallback,
the next steps after flashing and the license and source information. The installer script
`esp-web-tools` is loaded from unpkg.com at the exact version 10.0.1 (`crossorigin`); there is
no Subresource Integrity hash because unpkg rewrites the `?module` variant of the file, so a
hash would not be stable.

### How the site is built

The site is not committed. `.github/workflows/release.yml` (job `pages`) assembles it from the
release build artifacts and the template in `site/` (`index.html`, `style.css`; the placeholders
such as `@VERSION@` are replaced with `sed`) and deploys it with `actions/deploy-pages`:

| URL (relative to the site) | Content |
|---|---|
| `/` | Web flasher page |
| `/manifest.json` | esp-web-tools manifest: merged image, chip family ESP32-C3, offset 0 |
| `/ota/latest.json` | OTA manifest of the latest stable release (the `manifest.json` of the release: version, hardware revisions, `min_upgrade_from`, files with `url` relative to the site root, `sha256` and size) |
| `/firmware/<version>/` | `sm-esp32c3.app.bin`, `sm-esp32c3.merged.bin`, `SHA256SUMS`, `manifest.json`, `release-notes.md` |
| `/licenses/` | `LICENSE`, `NOTICE`, `THIRD-PARTY-LICENSES.md`, `LGPL-2.1.txt`, `components.txt`, `SOURCE.txt` |

Only the latest stable release is on the site. `.github/workflows/ci.yml` runs a secret scan
(gitleaks) and a compile check on every push and pull request.

### Cut a release

1. Move the entries of `[Unreleased]` in `CHANGELOG.md` to a new top section
   `## [YYYY.M.N] - YYYY-MM-DD` (`N` starts at 0 each month).
2. Check that `THIRD-PARTY-LICENSES.md` lists the versions pinned in the workflow.
3. Tag the commit as `YYYY.M.N` (no `v`) and push the tag: `git tag 2026.12.0 && git push origin 2026.12.0`.

The workflow fails when the tag, the top CHANGELOG version and the version compiled into the
firmware (`FW_VERSION`, shown in the start-up log and in `GET /data` as `firmware_version`)
differ, or when `THIRD-PARTY-LICENSES.md` does not list the exact versions of the core and the
libraries of the build. It then builds (esp32 core 3.3.12, WiFiManager 2.0.17, ArduinoJson 7.4.3),
creates the GitHub release with all files and deploys the site.

### Withdraw a bad release and roll back

1. Delete the release and the tag on GitHub (the tag: `git push origin :refs/tags/<bad tag>`).
2. Run the workflow **Release** manually (Actions → Release → Run workflow) with `tag` set to the
   previous good release. Only the `pages` job runs: it downloads the assets of that release,
   verifies `SHA256SUMS` and redeploys the site with them. The `github-pages` environment must
   allow deployments from the branch used for the run.

Kits that already installed the bad version need a newer release; a lower version is not
installed by the OTA client.

### Signing

Every release carries an Ed25519 signature over `sm-esp32c3.app.bin` (`sm-esp32c3.app.bin.sig`),
listed in `manifest.json` under `signature` and in `SHA256SUMS`.

- The private key is the secret `RELEASE_SIGNING_KEY` of the GitHub environment `release`, which
  only accepts release tags (`20??.*.*`). Only the `sign` job of `release.yml` can read it; that job
  runs no build tools. The key is never in the repository.
- The public key is `firmware/sm-esp32c3/release-signing.pub` (also published on the Pages site).
  The `sign` job verifies the signature with it and fails the release when it does not match.
- Verify a download by hand:
  `openssl pkeyutl -verify -pubin -inkey release-signing.pub -rawin -in sm-esp32c3.app.bin -sigfile sm-esp32c3.app.bin.sig`
- The OTA client that checks the signature in the kit and carries the public key is part of #7.

### Key rotation

1. Generate a new pair in your own terminal (`openssl genpkey -algorithm ed25519 -out new.key`,
   `openssl pkey -in new.key -pubout -out new.pub`) and back up `new.key` offline.
2. Release a firmware version that contains **both** public keys (old and new) and is still signed
   with the old key; wait until the kits have installed it (#7).
3. Replace the secret: `gh secret set RELEASE_SIGNING_KEY --env release < new.key`, replace
   `release-signing.pub`, and release again: the new versions are signed with the new key.
4. Remove the old public key from the firmware in a later release.

If the private key is compromised: remove the secret, publish a new public key through a release
that can still be verified by the old key (only possible when the old key is not in the attacker's
hands; otherwise kits have to be re-flashed over USB with the web flasher), and withdraw the
affected releases (see above).

### Local test

`./build.sh` builds into `./out` (ignored by git; `VERSION=…` sets `FW_VERSION`, default `dev`).
`./build.sh serve` also assembles a test copy of the site in `./out/site` and serves it with
`python3 -m http.server` on http://localhost:8000. Web Serial only works on `https://` or
`localhost`.

Without hosting: open https://espressif.github.io/esptool-js/, connect, and write
`sm-esp32c3.merged.bin` at address `0x0`. `sm-esp32c3.app.bin` is the application only, for
OTA updates.
