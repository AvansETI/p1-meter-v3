# Last status per MQTT server in the web interface (#90)

## Goal
The MQTT table on the status page (Server / State / Last status) shows the most recent connection event per
server, so the owner can see what happened last without opening the log. Today the column is filled from
`lastError`, which is `null` unless an error happened, so it is usually empty.

## Events
Per server the latest of three events is kept, with its time:

| Text | Source | Notes |
|------|--------|-------|
| `disconnected` | `MQTT_EV_DISCONNECTED` | |
| `logged in` | `MQTT_EV_CONNECTED` | CONNACK accepted: the broker accepted the credentials |
| `telegram sent` | successful `esp_mqtt_client_enqueue` of a meter datagram | not for log messages (#82) |

`esp_mqtt` has no separate "transport up" event, and the owner decided that `connected` does not need to be shown
apart: `logged in` is the connected state.

`telegram sent` replaces `logged in` as the latest event after the first publish, so the column normally reads
`telegram sent, 12 s ago`. After a drop it reads `disconnected, 2 min ago`, then `logged in, ...`.

## Implementation
- New `MqttLastStatus.h` (no Arduino dependency, host-testable like `MqttFailover`): per server an enum
  (`NONE`, `DISCONNECTED`, `LOGGED_IN`, `TELEGRAM_SENT`) and the `millis()` of the event.
  `record(server, event, nowMs)`, `text(server)`, `ageSeconds(server, nowMs)` (wrap-safe, uint32_t).
- Recorded in `mqtt_log_events()` (disconnect, login) and after a successful enqueue in the publish path
  (`telegram sent`), always for the server that was active at that moment.
- `NONE` stays empty. A server that is `not configured` is never recorded, so it stays empty.
- Reset on an MQTT settings change (same place as `mqttLastPublishMs = 0`) and on failover re-init.
- Not stored in flash; after a reboot the column starts empty until the first event.

## API and UI
- `/api/status`: per server `last_status` (string or `null`) and `last_status_s` (age in seconds or `null`).
  `lastError` stays as it is (it is also used by the error line).
- `WebUi.h`: third column shows `last_status + ', ' + dur(last_status_s) + ' ago'`; empty when `null`.
  The page already polls `/api/status`, so it updates without reload like State. The age is computed
  from the status response, as for `last_publish_s`.

## Privacy
Only the fixed texts above and an age are exposed: no username, password, token, SSID or IP, and no host in
the new fields. No new log lines, so the remote log format is unchanged.

## Out of scope
Remote log format or topic, new MQTT behaviour.

## Tests
`tests/mqtt_last_status_host_test.cpp`:
- empty after init; `not configured` server stays empty;
- transitions: login -> telegram sent -> disconnected -> login; latest event wins per server;
- two servers independent (failover to secondary leaves primary text intact);
- age calculation including `millis()` wrap-around;
- reset on re-init;
- text table contains no forbidden words (`password`, `user`, `ssid`, `token`).

Command: `g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/mqtt_last_status_host_test.cpp -o /tmp/mqtt_last_status_test && /tmp/mqtt_last_status_test`

## Release
Changelog entry; released as a numbered beta first.
