# Remote event log over MQTT (#82)

## Goal
The kit publishes its event log (#11) to the existing MQTT broker, so the log can be read remotely by EMON ID,
also after a crash, brown-out or watchdog reset. Storage and retrieval are in other repositories
(emon2influx-parser#10, p1-meter-app#99).

## Topic and payload
Same connection (TLS, failover) and same topic as the meter data (`smartmeter/raw`). The log message has the
single top-level key `log` (meter data uses `datagram`):

```json
{"log": {"signature": "2026-MNEXT-EMON-V02-AABBCC-DDEEFF", "level": "warning",
         "message": "WiFi connection lost", "uptime_ms": 123456, "timestamp": 1765190000,
         "fw": "2026.12.4"}}
```

- `signature`, `level`, `message`, `uptime_ms`, `fw` are always present.
- `timestamp` (Unix seconds UTC) is the time of the event, taken when it was logged; omitted while the clock is
  not synchronised, like in the meter data.
- `level`: `debug`, `info`, `warning`, `error`.
- QoS 0, not retained. Maximum payload `REMOTE_LOG_PAYLOAD_MAX` = 384 bytes; the message (at most 95
  characters in the ring buffer) is shortened, never the structure.

## Behaviour
- **Level** is a setting per kit (`LOG_LEVEL` in `config.json`, `POST /api/settings/log`, web interface "Remote
  log"). Default `warning`: warning and error are sent. Debug and info are for temporary support use. The setting
  applies without a reboot.
- **Reset reason** is logged with `smLogAlways()` (ignores the level) at start-up. It is published as soon as MQTT
  is connected, because events stay pending in the RAM ring until then. No flash is used.
- **Offline**: events stay only in the RAM ring (20 entries) of #11. Events overwritten before MQTT came up are lost.
- **No blocking, data first**: `remoteLogLoop()` runs in `loop()`, publishes at most one message per pass with the
  non-blocking `esp_mqtt_client_enqueue`, not within 500 ms after a data message, with a token bucket of 3 messages
  and then one per 2 s. A failing log publication is not logged (no feedback loop).

## Privacy
- `smLogLocal()` marks events that are only for the local log: everything with the WiFi name.
- Every published message passes `remoteLogSanitize()`, which replaces private, local and reserved IPv4 addresses and
  the kit's own IP and gateway (also when public) with `<ip>`, and MAC addresses with `<mac>`. Public server addresses
  (NTP, MQTT, DNS) are published unchanged (#126).
- A log message is at most 159 bytes; a longer one ends in `...` (`LogFormat.h`, #126).
- The WiFi name may be published in redacted form (#96): the caller wraps it in `REMOTE_LOG_SSID_BEGIN` /
  `REMOTE_LOG_SSID_END` and logs with `smLogSsid()`. The ring stores the readable text and the position of the name;
  locally the name is shown, a published message carries `<wifi ssid>` instead. Used for "WiFi connected to ..." and
  "Start-up: ... stored WiFi ... (...)" and "WiFi change to ... requested". `tests/remote_log_host_test.cpp` checks the redaction and that every
  `smLogSsid()` call uses the markers.
- Never log passwords, tokens, WiFi password, MQTT credentials or the web password hash, in any smLog variant.
  `tests/remote_log_host_test.cpp` fails when an `smLog(...)` call with arguments mentions password, token, psk,
  secret, ssid, credential or hash.

## Broker
The kit user needs publish rights on `smartmeter/raw` (it has them already, the log uses the same topic and
credentials). To be verified on the real broker by the owner of the ACL before release.

## Test
`g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/remote_log_host_test.cpp firmware/sm-esp32c3/RemoteLog.cpp -o /tmp/remote_log_test && /tmp/remote_log_test firmware/sm-esp32c3/sm-esp32c3.ino`
