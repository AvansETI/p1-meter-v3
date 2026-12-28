# SmartMeter firmware for the ESP32-C3 (hardware v3.1.1)

Port of `sm-esp8266` V1.7 to the SmartMeter hardware v3.1.1 with a LOLIN C3 Mini v2.1.0
(ESP32-C3). The functionality is the same: P1 telegrams are read, published to the research
MQTT server every 20 s, and offered locally through the web dashboard, the P1 data server
(port 3141) and mDNS (`p1-meter.local`, the name can be changed on the Settings page).

## What changed

Since 2026.12.12b10, the published MQTT telegram (`datagram.p1`):

- no longer contains the meter equipment identifiers (`0-0:96.1.1` and `0-n:96.1.0`); the meter type stays
  recognisable. The local copy (web interface, TCP server) is unchanged;
- holds the 20 s mean of the instantaneous values (power, voltage, current); meter readings stay the last
  value. The CRC is recalculated. The status page shows the number of telegrams with a CRC error, and the log
  holds one warning per 24 h with the counts.

Firmware V2.1:

- New attribute `timestamp` in the MQTT payload: the Unix time (UTC, whole seconds) at which the
  P1 telegram was received, taken from NTP (`pool.ntp.org`, `time.google.com`). The attribute is
  omitted while the time is not synchronised yet.
- Messages with a `timestamp` are published with QoS 1 and kept until the broker acknowledges them, messages without with QoS 0 (see "Delivery and buffering").
- The MQTT client switched from PubSubClient to the ESP-IDF MQTT client (part of the esp32
  core; no extra library). It runs in its own task and reconnects every 60 s by itself.
  The unused subscription to the own topic is dropped.
- Firmware version bumped to V2.1.

## What changed compared to sm-esp8266

| Topic | sm-esp8266 (rev 2.1) | sm-esp32c3 (v3.1.1) |
|---|---|---|
| Board | WeMos D1 mini (lite) | LOLIN C3 Mini v2.1.0 |
| P1 input | UART0 after `Serial.swap()`, inverted by a transistor | UART1 RX on GPIO10, inverted by the UART (`invert = true`) |
| Debug/config output | Serial1 (TX only) | USB-C (USB CDC) |
| Status led | external RGB led on D6/D1/D5, on/off | WS2812 of the board (GPIO7) only, one colour at a time at low brightness; no external led |
| Factory reset | Button held during power-up | Board button (GPIO9) held **5 s while running**; GPIO9 low at power-up starts the ROM download mode |
| WiFi | Defaults | Power save (modem sleep) off, 802.11b rates off (station and configuration portal) |
| Signature | `2019-ETI-EMON-V01-<chip id>-<flash id>` | `2026-MNEXT-EMON-V02-<MAC[0..2]>-<MAC[3..5]>` (station MAC address) |
| MQTT payload | `{"datagram":{"p1":…,"signature":…,"s0":{…},"s1":{…}}}` (s0/s1 always 0) | `{"datagram":{"signature":…,"timestamp":…,"p1":…}}` |
| Event log | none (debug prints only) | ring buffer of the last 20 events (debug/info/warning/error), on USB serial and `GET /logging` |
| Start-up | `delay(2000)` for the serial swap | none; the MCP130/MCP120 supervisor holds the chip in reset until the buffer capacitor is charged |

The WiFi settings follow the power budget of the hardware design: the P1 port supplies at
most 250 mA and the buffer capacitor only bridges short transmit bursts, so long 802.11b
frames are avoided and the status led is kept at low brightness (see [Status led](#status-led)).


## MQTT payload

The kit publishes at most once every 20 s on the topic `smartmeter/raw`. This is the contract for consumers:

```json
{"datagram":{"signature":"2026-MNEXT-EMON-V02-A1B2C3-000000","timestamp":1796220200,"p1":"<P1 telegram>"}}
```

| Attribute | Contents |
|---|---|
| `signature` | `2026-MNEXT-EMON-V02-<MAC[0..2]>-<MAC[3..5]>`, the full station MAC address in hex |
| `timestamp` | Unix time (UTC, whole seconds) at which the telegram was received; left out while the clock is not synchronised. Use it instead of the time inside the telegram, which is not reliable |
| `p1` | The P1 telegram as text, shortened and averaged (below) |

New attributes may be added to `datagram`; existing ones do not change. A consumer only needs `signature` and `p1`.
The same topic also carries event log messages with the single top-level key `log`
(`docs/design/2026-12-08-remote-log.md`): skip messages without `datagram`.

### Removed and changed fields

| Field | Change | Reason |
|---|---|---|
| `s0`, `s1` (next to `p1` in sm-esp8266) | Removed | Empty stubs, always 0, and no consumer used them |
| `0-0:96.1.1` in the telegram (electricity meter identifier, EAN) | Line removed | Privacy: it identifies the connection point and so the household |
| `0-n:96.1.0` in the telegram (identifiers of M-Bus devices such as the gas meter) | Line removed | Privacy, as above |
| Instantaneous values (power, voltage, current) | Mean over the 20 s window | A meter sends up to every second; one sample per 20 s would miss what happened in between |

The meter type stays recognisable, meter readings are the last known values and the CRC is recalculated. The web
interface and the TCP server on the local network still give the complete telegram.

### Checking the payload

Do this after a change to the publish code:

1. Read one message of a test kit: `mosquitto_sub -h <broker> -t smartmeter/raw -C 1` (add the port, TLS options
   and credentials of the broker).
2. The top-level key is `datagram`, with exactly `signature`, `timestamp` (integer, within 5 s of now) and `p1`.
3. `p1` starts with `/`, ends with `!` and the CRC (DSMR 4 and 5), and has no `96.1.1` or `96.1.0` lines.
4. The consumer stores the reading under the signature of the kit.

The removal of identifiers and the averaging have host tests (`tests/p1_mask_host_test.cpp`,
`tests/p1_average_host_test.cpp`).

## Status led

All states (start, idle, MQTT, flash per telegram, errors, config portal, factory reset) are shown on the
WS2812 of the board only; GPIO3/1/0 are unused. One colour is on at a time at `ONBOARD_LED_LEVEL` (128 of
255, about 10 mA estimated from ~20 mA per channel at full level), so the average current stays far
below the 250 mA of the P1 port.

Still to verify on hardware (not done yet):

- [ ] Measured average current with the led in each colour (value: _tbd_ mA).
- [ ] Colours clearly distinguishable through enclosure v4.6; raise or lower `ONBOARD_LED_LEVEL` if not.

## Pins (LOLIN C3 Mini on SmartMeter v3.1.1)

Hardware v3.0 and v3.1 are not released; v3.1.1 is. The ESP is fed through the 3V3 pin by an own LDO behind the
buffer capacitor (from the P1 port); on USB only, the regulator of the LOLIN powers it and the buffer capacitor is not
charged. Data Request is fed by the hardware, without a GPIO. IO0, IO1 and IO3 are free. Details: `hardware/README.md`.

| GPIO | Function |
|---|---|
| 10 | P1 data (RXD), inverted |
| 7 | WS2812 on the board (status led) |
| 9 | Board button: factory reset (hold 5 s) |
| EN | Supervisor MCP120-300 on the 3V3 net, holds EN low below 3.0 V |

## Local web API

| Endpoint | Content |
|---|---|
| `GET /` | Dashboard |
| `GET /data` | Measurement series, `sample_unix` (time of each sample), `hours` (`start`, `delivery`, `return_delivery`: kWh per hour, `null` = unknown), `power` (`start`, `step` in seconds, `net`: average net power in kW per step over the last 24 hours, `null` = unknown), DSMR version/timestamp, `firmware_version`, `ota` (`enabled`, `channel`, `last_check`, `state`), `time_synced`, `timestamp` and `unix` (only when synchronised) and `time` (see Time sync) (JSON) |
| `POST /api/p1/scan` | Search for a meter: the UART listens at 9600 and 115200 baud in turn until a telegram is read, then saves that baud rate (202 started, 409 when a meter is connected or a search runs); progress in `p1.scan` of `/api/status` |
| `POST /api/mqtt/reconnect` | Drop the MQTT connection and connect again at once, primary server and TLS first (202; 409 without WiFi or during an installation, 429 within 10 s). Needs the CSRF token and the password when set. |
| `POST /update/check` | Look in the selected channel for a newer firmware and report its version, without installing (202 queued, 409 with the reason when not possible); `POST /update/install` installs the version that check found (409 when none is known); needs the password when one is set and the `X-CSRF` header |
| `POST /api/settings/network`, `/network/confirm` | `{mode: "dhcp"\|"fixed", ip, mask, gateway, dns1, dns2}`; a change of address is undone after 2 minutes unless confirmed (confirming needs no login) |
| `POST /api/settings/txpower` | `{"adapt": true}`: adapt the WiFi TX power to the signal (default), `false` = the chosen power, `"level_dbm"`: 2, 5, 8.5, 11 (default), 13, 15, 16.5, 18 or 20; from 16.5 use an external USB supply; saving also lifts the limit set after a brown-out |
| `GET /api/status` | Public status: `signature`, `wifi` (incl. `rssi`, `rssi_avg`, `tx_power_dbm`), `mqtt` (`connected`, `qos`, `port` in use, `tls`: `tls_verified`, `tls_unverified`, `plain`, `plain_fallback` or `waiting_time`, `tls_warning`, `servers` with the same `tls` fields, `last_publish_s`, `last_error`), `p1` (`last_telegram_s`, `baud`, `telegrams`, `meter_brand`, `meter_model`, `dsmr`), `tcp` (`port`, `clients`, `list` of client addresses, `names`: their DNS names or ""), `firmware`, `uptime_s`, `time`, `ota`, `password_set`, `wifi_change` (`null` or `{result: ok\|failed, reason, at_s}`, `at_s` = uptime) |
| `GET /api/session` | `{password_set, logged_in, csrf}`; the `csrf` token goes in the `X-CSRF` header of every POST |
| `POST /api/login`, `/api/logout` | Start or end a session (`{"password":"..."}`) |
| `GET /api/settings` | Settings without secrets (passwords only as `"set": true`; per MQTT server also `tls`, `tls_fallback`, `plain_port`); login needed when a password is set |
| `POST /api/settings/mqtt`, `/p1`, `/tcp`, `/updates` | `{host,port,tls,tls_fallback,plain_port,user,password,secondary}` (`tls`, `tls_fallback` and `plain_port` are optional, missing = unchanged, also in `secondary`; empty or missing password keeps the stored one), `{baud}` (115200 or 9600), `{port}` (1024-65535, not 80), `{enabled,channel}` |
| `POST /api/settings/wifi` | `{ssid,password}` (SSID 1-32 characters, password 8-63 or empty for an open network); answers `202 {"ok":true,"applying":true}` at once, see WiFi change below (409 while a change runs) |
| `POST /api/password` | `{"new":"..."}` sets, `{"current":"...","new":"..."}` changes, `{"current":"...","remove":true}` removes the password |
| `GET /logging` | Event log (JSON), oldest first; optional `?level=debug\|info\|warning\|error` as minimum level (400 on an unknown level); also `firmware_version`, `timestamp` (only when synchronised) and `time_synced`; every entry has its own local `timestamp` (worked out from its uptime, so also entries from before the first sync get a time once synchronised) |
| TCP port 3141 (setting `tcp_port`) | Raw P1 telegrams |

Example `GET /logging?level=warning`:

```json
{ "firmware_version": "2026.12.12b3", "uptime_ms": 3605120, "total": 12, "dropped": 0,
  "entries": [
    { "uptime_ms": 61200, "level": "warning", "message": "No P1 telegram for 60 s (cable, baudrate 115200?)" },
    { "uptime_ms": 3600011, "level": "error", "message": "MQTT error type 1, code 5, retry in 60 s" } ] }
```

Logged events: start-up with reset reason (brown-out = warning, crash/watchdog = error; see the table below),
WiFi connected/lost/reconnected with RSSI, MQTT connected/disconnected/error (with error details)
and failed publishes, P1 silence (>60 s) and recovery, truncated or incomplete telegrams,
configuration file/LittleFS errors, mDNS failure and factory reset. The log lives in RAM
(20 × 96 characters) and is lost on a restart; `total`/`dropped` show how many events did
not fit. The Logging tab has a Download button that saves the shown events (the same JSON as `/logging`) as `kit-log.json` for a support request. The log contains no passwords. The FSM trace (`DEBUG_PRINTF`) stays on the serial
output only.

Reset reasons in the start-up line (`Start-up, firmware …, reset reason N (name)`), from ESP-IDF
`esp_reset_reason_t`:

| N | Name | Meaning | Level |
|---|---|---|---|
| 1 | power-on | Supply switched on | info |
| 3 | software restart | `ESP.restart()`, for example after an update or a WiFi change | info |
| 4 | crash (panic) | Exception in the firmware | error |
| 5 | interrupt watchdog | Interrupt handler blocked too long | error |
| 6 | task watchdog | A task did not respond in time | error |
| 7 | other watchdog | Another watchdog fired | error |
| 8 | deep sleep | Wake-up from deep sleep (not used) | info |
| 9 | brown-out | Supply voltage too low: check the P1 current limit, buffer capacitor or USB adapter | warning |
| 0, 2, 10–15 | unknown, external pin, USB, JTAG, eFuse error, power glitch, CPU lock-up | Rare; the name is shown in the log | info |

### Settings and security

Design: `docs/design/2026-12-02-web-interface.md`. The dashboard at `/` is a self-contained page
(`WebUi.h`, compiled in as the gzipped `WebUiGz.h`: run
`python3 tools/gzip_web_ui.py` from the repo root after a change; no internet needed) with status, charts and the settings forms; the `/api/` calls
below are what it uses. All answers are `{"ok":true,...}` or `{"ok":false,"error":"..."}` with a
matching HTTP code (400 invalid input, 401 login needed, 403 CSRF/Origin, 429 login lockout with
`retry_after`).

- Changes to the MQTT client, baud rate (9600 = 7E1, 115200 = 8N1) and TCP port (listener and
  mDNS record) apply at once, without a reboot. `tcp_port` is a new key in the LittleFS config;
  a missing key means 3141, so existing configs keep working.
- **WiFi change with rollback:** the old and new credentials and `state=trying` go into NVS
  namespace `web` before the kit disconnects. From `loop()` (P1 reading and the TCP server keep
  running) it tries the new network for 20 s. On success the state is cleared and the new IP is
  logged; reconnect at `http://p1-meter.local` or the new address. On failure it goes back to
  the old network (20 s), logs a warning and shows `wifi_change` (`failed` + reason) in
  `/api/status`. If the old network is gone too, the kit restarts and the existing start-up flow
  opens the WiFiManager portal. A reset or power loss during the change leaves `state=trying`: the
  next boot tries new, then old, then the portal. SSIDs may be logged, passwords never. The
  credentials in the state are stored like the WiFi settings (plain, in NVS) and removed after the
  change.
- **No password by default**: then anyone on the local network can change the settings and start
  an update. Set a password with `POST /api/password` to prevent that.
- The password is stored as PBKDF2-HMAC-SHA256 (16-byte salt, 8000 iterations) in NVS namespace
  `web`; sessions (max 3, 15 min idle, cookie `sid`) are only in RAM. Every POST needs the
  `X-CSRF` header and an `Origin` that matches `Host`.
- After 5 failed logins within 10 min each attempt is delayed by 30 s, doubling per failure up to
  10 min. Failures and lockouts are in the event log, without the entered value.
- **The traffic is plain HTTP, not encrypted.** Do not reuse the password anywhere else.
- **Forgotten password: factory reset** (hold the button 5 s). It erases the WiFi settings, the
  config and the NVS namespaces `web`, `ota` and `time`; the kit is back at the default (no password).
- Host test: `g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/web_logic_host_test.cpp firmware/sm-esp32c3/WebLogic.cpp -o /tmp/web_logic_test && /tmp/web_logic_test`.

## Delivery and buffering

Design: `docs/design/2026-12-27-mqtt-buffer.md`.

- During an update check and download MQTT is paused to free memory; telegrams are kept. Before the restart into a
  new version the kit connects again and sends them (30 s at most).
- A telegram with a `timestamp` is kept in RAM (up to 48 KB, only in use while something waits; less when little memory is free) until the broker acknowledges it (PUBACK): at least 23
  telegrams of the maximum size, usually about 10 minutes. It is sent oldest first, one at a time, at least 250 ms
  apart, and sent again after a reconnect or 20 s without acknowledgement. When the buffer is full the oldest is dropped.
- A telegram without a `timestamp` is sent once with QoS 0 and never kept.
- The setting "Delivery" (`qos` in `POST /api/settings/mqtt`, default 1) set to 0 sends everything once without buffer.
- `/api/status`, `mqtt`: `queued`, `dropped` and `untimed` (since start-up) and `last_ack_s`.
- The buffer is empty after a restart, power loss or update.
- A telegram can arrive twice (lost PUBACK); it has the same `signature` and `timestamp`.
- To keep messages on the broker while a consumer is offline, the consumer needs a persistent session (fixed client ID,
  clean session off) and a QoS 1 subscription, and the broker needs queue limits that cover the outage.

## MQTT over TLS

Releases are built with a 4 KB TLS send buffer (`tools/small_tls_sdk.py`, design
`docs/design/2026-12-28-small-tls-buffers.md`). A build with the Arduino IDE uses the stock core with 16 KB.

Each MQTT server has its own setting **Encrypt (TLS)** (`MQTT_TLS` / `MQTT2_TLS` in `config.json`). A new or reset kit
connects to `mqtt.sendlab.nl` on port **8883** with TLS on. The certificate chain is checked against the
Let's Encrypt roots in `MqttCerts.h` (ISRG Root X1 and X2) and the host name is checked too.

- **Certificate problem = warning.** When the certificate is expired or not yet valid, the host name does not match or
  the server is not trusted, the kit logs a warning with the reason and stays connected: the connection is encrypted
  but the server is not verified (a man in the middle could read the login). The status shows "certificate not
  verified" in the warning colour. The kit tries a verified connection again after 5 min, 10 min and then every 15 min.
- **Fall back to plain MQTT.** With *Fall back to plain MQTT if TLS fails* (default on, `MQTT_TLS_FALLBACK`) the kit
  uses the **plain port** (default 1883, `MQTT_PLAIN_PORT`) after 3 failed TLS attempts, 5 s apart (no TLS
  listener, handshake or TCP error; a single hiccup no longer triggers the fallback). While the next attempt waits
  `/api/status` shows `tls_attempt` (failed attempts so far) per server. The attempts of one round are also spaced
  from the update check and the other heavy steps (1 s after the IP address, 1 s between steps) to keep the
  current peaks on the P1 port apart (#127). A refused login is not a TLS failure. Plain MQTT is a warning in the status, and
  TLS is retried like above. Only when plain also fails is the server failed and the secondary tried (#12). With
  the fallback off the kit never sends plain on a TLS server. The mode is kept in RAM, so a restart starts with TLS.
- **Clock needed.** With TLS on the kit starts the MQTT client only when the time is synchronised; the status shows
  "Waiting for time synchronisation (TLS)". After 10 minutes without time this counts as a TLS failure: with the
  fallback on the kit goes to plain, otherwise it keeps waiting.
- **Port.** Switching TLS in the settings changes the port only when it is the default of the old mode (8883 to 1883
  when TLS goes off, 1883 or 11883 to 8883 when it goes on).
- **Migration.** A `config.json` without `MQTT_TLS` (older firmware) is migrated once, only for the default host:
  primary `mqtt.sendlab.nl` on port 11883 or 1883 gets TLS on and port 8883 (the old port becomes the plain port).
  A custom host, another port and the secondary server stay as they are with TLS off; the status shows that the
  connection is not encrypted. The migrated config is written first; on a write error the old config stays and the
  migration is tried again at the next start.
- **Downgrade.** An older firmware ignores `MQTT_TLS` but reads port 8883 and connects without TLS, which fails. After
  a downgrade set the port again (for example 11883) or reset the settings.

Design: `docs/design/2026-12-07-mqtt-tls.md`. Host test: `g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/mqtt_tls_host_test.cpp firmware/sm-esp32c3/MqttTls.cpp firmware/sm-esp32c3/MqttFailover.cpp -o /tmp/mqtt_tls_test && /tmp/mqtt_tls_test`.

## Time sync

Design: `docs/design/2026-12-02-ntp-time-sync.md`. `TimeSync.cpp` runs the ESP-IDF SNTP client
(poll mode) after WiFi is up. Settings are in NVS namespace `time`: `srv1`..`srv3` (defaults
`pool.ntp.org`, `time.google.com`, `time.cloudflare.com`) and `tz` (default `Europe/Amsterdam`;
also Brussels, Berlin, Paris, Madrid, Rome, Vienna, Zurich, Copenhagen, Stockholm, Oslo,
Warsaw, London, Lisbon, Helsinki, Athens, UTC). There is no settings UI yet (#9).

- The system clock is UTC; the zone is only used for the local strings.
- At every sync the offset is measured before the clock is corrected (step from 1 s, slew below)
  and the drift is estimated. Until the drift is known the interval is 900 s; then it is `1 s / drift` between 300 s and 21600 s (6 h), +-10 % jitter, never above 6 h.
  An offset above 2 s triggers one confirming sync after 10 s.
- A sync that does not complete in time is a warning in the log; the next server is tried after a
  backoff of 15 s doubling up to 300 s. Sync is paused while an OTA download runs.
- Synchronised means: the last sync succeeded and is not older than `min(8 h, 4 s / max(drift, 50 ppm))`.
  When not synchronised `timestamp`/`unix` are omitted, MQTT has no `timestamp` and uses QoS 0.
- `GET /data` has `time`: `zone`, `synced`, `last_sync`, `last_offset_ms`, `drift_ppm`, `interval_s`
  and `server` (`null` while unknown). The dashboard shows the local time, ticking every second and
  re-aligned every 30 s.
- Test build: `-DTIMESYNC_SIMULATED_DRIFT_PPM=400` adds a software drift to the clock reading, so the
  interval shortens. Host test: `g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/time_sync_host_test.cpp -o /tmp/time_sync_test && /tmp/time_sync_test`.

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

## Automatic updates (OTA)

The firmware updates itself from signed releases on GitHub Pages
(`https://avanseti.github.io/p1-meter-v3/stable.json` or `beta.json`). Design:
`docs/design/2026-12-02-ota-updates.md`; version scheme, channels and promotion: see
"Versions, channels and promotion" below.

**Kits flashed with V2.0 have no OTA client and must be reflashed once** over USB or the web
flasher. The first OTA-capable release is the baseline. Builds with version `dev` (the
default of `build.sh`) never update themselves; set `VERSION=YEAR.MONTH.N` to test.

- **When:** after WiFi is up and before MQTT starts (hard 5 s budget; the time must be known through
  NTP, otherwise the check is skipped), then every 24 h plus a random 0-6 h. A check never
  happens within 5 min of the previous one (also not after resets), after a failure the wait
  grows as min(2^n × 5 min, 24 h), and not within 24 h after a brown-out reset.
- **Settings:** the Settings page of the web interface has "Automatic updates" (default on) and the channel
  (`stable` or `beta`; the old name `prerelease` is read as `beta`), stored in NVS namespace `ota`,
  separate from WiFi and MQTT. The configuration portal only asks for the WiFi network.
  With automatic updates off nothing is checked, also not at start-up. The dashboard footer
  shows the version, the channel and the update state; its check button (`POST /update/check`) only looks in the selected channel and shows the newest version (`ota.latest`, `ota.available` in `/api/status`); the install button (`POST /update/install`) is enabled only when that check found a newer version and installs it. The check
  but skips only the 24 h interval, not the other rules.
- **Accepted:** hardware revision (`HW_REVISION`, default `v3.0`, override with
  `-DHW_REVISION=\"v3.1\"`) listed in the manifest, version newer than the running one, running
  version not below `min_upgrade_from`, version newer than a rolled back one; only https URLs on
  `avanseti.github.io`, TLS verified against the pinned roots ISRG Root X1 and GTS Root R1 (`OtaCerts.h`).
- **Install:** 4 KB reads with short pauses (about 40 KB/s) and no change of the WiFi TX power,
  from the main loop, so P1 reading and MQTT go on. It starts and reboots only with no publish in
  flight and no partial telegram; gaps over 3 telegram intervals are logged (`OTA gap`). SHA-256
  and the Ed25519 signature (key in `OtaKey.h`, from `release-signing.pub`) are verified over the
  new slot **before** it is selected; a failure leaves the running firmware untouched.
- **Rollback:** the new image cancels the rollback only with WiFi and (a P1 telegram or MQTT)
  within 5 min; otherwise, or after a crash, the old image returns and that version is not
  tried again until a newer one is released (NVS `rolled_back_ver`).

### Versions, channels and promotion

An OTAP regime: a release goes through numbered beta builds on test kits before everyone gets it.

- **Release:** `YEAR.MONTH.N` (for example `2026.12.1`). **Beta:** `YEAR.MONTH.NbM`, beta `M` (1, 2, 3, ...)
  of the upcoming release `YEAR.MONTH.N` (for example `2026.12.1b13`; no leading zeros).
- **Order:** `2026.12.0` < `2026.12.1b1` < `2026.12.1b13` < `2026.12.1` < `2026.12.2b1`. A beta is always older
  than its own release, so a kit on a beta moves to the release when it is published.
- **Channels:** a kit on `stable` installs releases only; a kit on `beta` installs the newest version of
  either kind. `stable.json` is the newest release, `beta.json` the newest of all. `prerelease.json` is a
  copy of `stable.json` for kits up to 2026.12.9: they cannot read a beta version, so they reach a beta only
  through the web flasher (without erasing) and then use the `beta` channel.
- **Back from a beta:** a kit on a beta with channel `stable` can go back to the previous release over the air, but
  only with the buttons: "Check for update now" shows e.g. "2026.12.9 is available (back from beta 2026.12.10b2)" and
  "Go back to 2026.12.9" installs it after a confirmation that it is an older version. The daily automatic check never
  moves a kit back; it waits for a release newer than the beta. A kit on a release never goes back to an older release.
- **Stages:** Development (local build, USB) → Test (betas as GitHub pre-releases, channel `beta`) →
  Acceptance (the last beta, a release candidate, runs on the owner's kits for the agreed period) →
  Production (the release, channels `stable` and `beta`).

Promotion needs an explicit approval of one beta; a release tag is refused without it:

1. Tag and push the beta (`git tag 2026.12.1b1 && git push origin 2026.12.1b1`); the top entry of
   `CHANGELOG.md` is `## [2026.12.1b1] - date`. The workflow builds, signs and publishes a pre-release and
   `beta.json`; `stable.json` is not touched.
2. After the acceptance period the owner runs Actions → **Approve beta** with the beta tag. The run waits
   for a reviewer of the environment `acceptance`; the approval, who gave it and the commit are stored as
   `APPROVED.json` on that pre-release. Only the newest beta of a release can be approved.
3. Tag the **same commit** as the approved beta with the release version (`git tag 2026.12.1 <commit>`) and
   push it. The CHANGELOG is not touched (the top entry stays the approved beta; the release notes are the entries
   of all betas of that release). The job `gate` of the release workflow stops before building or signing with
   "no approved beta for 2026.12.1" or "commit differs from approved beta 2026.12.1b13". A fix after the
   approval is a new beta (`b14`) that has to be approved again. The notes of the release say
   `Promoted from 2026.12.1b13, approved on <date> by <approver>`.

One-time repository setup: environment `acceptance` with the owner as required reviewer, and the environment
`release` (signing key) restricted to tags `20??.*.*`, which includes betas.

Events appear in `/logging` as `OTA ...` (check start/skip, manifest, download progress, sha256,
signature, reboot, valid, rollback, failure).

## First use

1. Power the kit over USB-C (recommended for the first configuration).
2. Connect to the WiFi network **MNEXT EMON Config** and enter the WiFi and MQTT settings.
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
| `/stable.json`, `/beta.json` (`/prerelease.json` is a copy of `stable.json`) | OTA manifest of the newest release / the newest of any kind (beta or release) (the release `manifest.json` with absolute https URLs: version, hardware revisions, `min_upgrade_from`, files with `sha256` and size, signature) |
| `/firmware/<version>/` | `sm-esp32c3.app.bin`, `sm-esp32c3.merged.bin`, `SHA256SUMS`, `manifest.json`, `release-notes.md` |
| `/licenses/` | `LICENSE`, `NOTICE`, `THIRD-PARTY-LICENSES.md`, `LGPL-2.1.txt`, `components.txt`, `SOURCE.txt` |

The latest stable release and the newest beta (when newer than the stable release) are on the site. `.github/workflows/ci.yml` runs a secret scan
(gitleaks) and a compile check on every push and pull request.

### Cut a release

New versions always go out as a beta first, see [`docs/releasing.md`](../../docs/releasing.md) for the full
procedure (beta, acceptance, approval, release).

1. Move the entries of `[Unreleased]` in `CHANGELOG.md` to a new top section
   `## [YYYY.M.NbM] - YYYY-MM-DD` (`N` starts at 0 each month, `M` counts the betas of that release).
2. Check that `THIRD-PARTY-LICENSES.md` lists the versions pinned in the workflow.
3. Tag the commit as `YYYY.M.NbM` (no `v`) and push the tag: `git tag 2026.12.1b1 && git push origin 2026.12.1b1`.
   A release `YYYY.M.N` is only accepted on the commit of an approved beta of the same release (see "Versions,
   channels and promotion"); its top CHANGELOG entry is that beta.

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
