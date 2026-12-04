# Two MQTT servers with automatic failover (#12)

Status: proposed. Related: #3 (base functionality), #8 (payload), #9 (settings UI), #11 (event log), #14 (QoS and buffering).

## Starting point

One server (`mqtt_remote_host`/`mqtt_remote_port`, user, password in `app_config`, `config.json` keys `MQTT_*`).
`mqtt_init()` creates one ESP-IDF MQTT client (`esp_mqtt_client`) that reconnects itself every
`MQTT_RETRY_TIMEOUT` (60 s). `mqtt_heartbeat()` publishes every 20 s when `mqttConnected`, otherwise only logs.
`/api/status` shows host, port and connection state; `/api/settings` shows the single server.

## Decisions

| Topic | Decision |
|---|---|
| Structure | New `MqttFailover.h/.cpp` with the pure state machine (no Arduino/IDF dependency, host test like `tests/ota_host_test.cpp`). `sm-esp32c3.ino` only feeds it events (connected, disconnected, error, publish ok/fail, `millis()`) and acts on its decisions (start client with server 0 or 1). |
| Clients | One client at a time. A switch stops and destroys the client and creates a new one with the other server (existing `mqtt_init()` generalised to a server index). No second client in standby: RAM and a second TCP/MQTT session are not worth it. |
| Failure detection | The active server is *failed* when no MQTT connection has been established for `MQTT_FAIL_AFTER_MS` = 45 s (connect error, refused, DNS failure, or disconnect that does not recover), or when it is connected but 3 consecutive publish attempts fail (`enqueue < 0`). Counting is per server; a successful connect resets the timer. |
| Connect timeout | `cfg.network.timeout_ms` = 5 s and `reconnect_timeout_ms` = 10 s while a secondary is configured (today 60 s). The client runs in its own task, so a slow connect never blocks P1 reading, the web interface or the TCP server. With one server only, the 60 s reconnect stays as it is. |
| Failover time | Worst case ~45 s detection + one 5 s connect to the secondary, so **under 60 s**, well within the "under 2 minutes" of the issue. Documented in the README. |
| Failback | **Yes, to the primary.** While on the secondary, the primary is probed at 5 min, then 10 min, then every 15 min (backoff, reset on a switch). A probe is a real switch back: the client is recreated with the primary, and if it does not connect within 15 s the kit returns to the secondary. A probe is not logged as a switch, only the result (`Primary reachable again, switching back` or at debug level a failed probe). |
| Why failback | The primary is the research infrastructure's preferred broker; staying on a secondary forever would hide that the primary is down and would need a reboot or settings change to return. The cost is one short gap per probe (max 15 s without publishing on a 20 s interval, so at most one skipped telegram). |
| Minimum dwell | 2 minutes on a server after any switch before a failover *away from it*, except when the server never connected after the switch (then the next candidate is tried after the normal 45 s). No dwell for the first start. Prevents flapping with a server that connects and drops. |
| Both down | Alternate: after both servers failed, wait with backoff 10 s, 20 s, 40 s, 60 s (max) and try the other one each time. The state machine never reboots the kit; P1 reading, web interface and TCP server are unaffected (the MQTT client runs in its own task). |
| Telegram during outage | No queue. The next scheduled telegram (every 20 s) is published to whichever server is connected; the newest wins. QoS 1 messages enqueued just before a drop may be lost or, in rare cases, delivered twice by the client's own retry; the bound is one telegram (matches the issue's "documented bound"). Buffering stays with #14. |
| No duplicates | Only the active client exists, so only the active server receives telegrams. |
| Payload | Unchanged, same `mqtt_id` signature and topic on both servers (#8). |

## Settings and configuration

- `app_config`: primary keeps the existing fields (`mqtt_username`, `mqtt_password`, `mqtt_remote_host`, `mqtt_remote_port`).
  New secondary fields `mqtt2_username`, `mqtt2_password`, `mqtt2_remote_host`, `mqtt2_remote_port`. Empty host = no secondary.
- `config.json`: new keys `MQTT2_USERNAME`, `MQTT2_PASSWORD`, `MQTT2_HOST`, `MQTT2_PORT`. Missing keys (older config) mean no secondary, so an
  update changes nothing for existing kits. **Size:** the config reader warns above 1024 bytes; the four new keys add
  about 100 bytes, still under it. The limit is raised to 2048 anyway.
- Validation reuses `webValidMqttHost/Port/User/Password`. New rule in `WebLogic`: `webMqttServersDistinct(host1, port1, host2, port2)`;
  identical host (case-insensitive) and port are refused with 400 "primary and secondary server are the same". Clearing the secondary host removes the secondary (port and credentials are cleared too).
- WiFiManager portal: four extra parameters under "Secondary MQTT server (optional)". Same validation on save; an invalid or identical secondary is dropped with a log warning.
- Changing a server in the web interface restarts the client like today (`mqtt_init()`), and resets the failover state to "primary, first start".

## Interface

- `GET /api/settings`: `mqtt` stays (primary, unchanged shape) and `mqtt2` is added with `host`, `port`, `user`, `password.set`.
  The password is never returned, same as now.
- `POST /api/settings/mqtt`: accepts an optional `secondary` object with the same fields; `{"secondary":null}` or an empty host removes it.
  Same auth and CSRF rules.
- `GET /api/status`: the `mqtt` object gets `active` (`"primary"` or `"secondary"`), `servers` = array of two
  `{role, host, port, state, lastError}` with `state` one of `connected`, `connecting`, `failed`, `standby`, `not configured`, and keeps `connected`,
  `host`, `port` (of the active server) and the last publish age. Neither `/api/status`, `GET /data` nor the log contain credentials.
- Status page: the MQTT line shows the active server and a small table with both states and the last error.
- Event log (#11): one entry per switch with the reason, for example
  `MQTT primary unreachable (state -2), switching to secondary` and `MQTT primary reachable again, switching back`.
  Connect/disconnect messages name the server role. Credentials are never logged.

## Risks

- Recreating the client on every probe briefly drops the working secondary session. Bounded by the 15 s probe and the backoff, and at most one telegram is skipped per probe.
- A server that accepts TCP but never acks (half-dead broker) is only detected through failed publishes, which are not visible with QoS 0 (`enqueue` succeeds). Accepted: the client's own keepalive (default 120 s) drops the connection and failover follows.
- DNS failures look like connect errors; both servers on the same name server go down together. Not solvable on the kit.
- Flash wear: no extra writes, the failover state lives in RAM only.

## Test plan

Host tests (`tests/mqtt_failover_host_test.cpp`): single server never switches; fail after 45 s without connection; fail after 3 publish failures;
dwell time blocks a quick second switch; failback probe schedule (5, 10, 15, 15 min) and return to the secondary after a 15 s failed probe; both down
backs off 10 to 60 s and alternates; reset on settings change; `webMqttServersDistinct`. Then on a kit (the acceptance criteria): only primary, unchanged
behaviour; block the primary at the firewall and watch the secondary take over in under 60 s with the log line; unblock and watch the return; block both,
no reboot, web interface and port 3141 stay up, publishing resumes; flap the primary and check no switch faster than 2 minutes; check `/api/status`,
`GET /data` and the log for credentials.

## Release

Genuine feature, so a numbered beta first (`2026.12.N` beta), stable only by promoting an approved beta.
