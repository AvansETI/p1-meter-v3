# Web interface for status and settings (#9)

Status: proposed. Builds on #13 (time block on the dashboard) and #7 (update check). Related: #11 (event log), #12 (MQTT failover).

## Decisions

| Topic | Decision |
|---|---|
| Password | **Optional. Default: none, and then none is needed** to change settings or start an update. Once set, it is required for everything that changes state or shows settings. Status, emon ID, `/data` and `/logging` stay public. |
| UI delivery | One self-contained page embedded in the firmware (`WebUi.h`, PROGMEM): no CDN, no jQuery/Bootstrap/Chart.js, and no longer the `body.html` fetched from GitHub. About 15-20 KB of HTML/CSS/JS, mobile-first, own small canvas line chart for the existing `/data` series. The app partition is at 74 %, so this fits. `/data` and `/logging` keep their format. |
| API | JSON under `/api/`. Existing `GET /data`, `GET /logging` and `POST /update/check` stay (the last one now behind the same auth). |
| Storage | Web password hash, salt and session settings in NVS namespace `web`. MQTT host/port/user/password, baud rate and the new `tcp_port` stay in the LittleFS config (`tcp_port` is a new key; a missing key means 3141, so existing kits keep working). Time and OTA settings keep their own namespaces. |

## Endpoints

| Method and path | Auth | Purpose |
|---|---|---|
| `GET /api/status` | public | signature (emon ID), WiFi (SSID, RSSI, IP), MQTT (connected, seconds since last publish, last error), P1 (seconds since last telegram, baud rate), TCP (port, clients), firmware, uptime, time block (#13), OTA state, `password_set`, `wifi_change` result |
| `GET /api/session` | public | `{password_set, logged_in, csrf}`: the CSRF token for this browser |
| `POST /api/login`, `/api/logout` | public | session start/end |
| `GET /api/settings` | when password set | non-secret settings (MQTT host/port/user, baud, TCP port, update channel, SSID); secrets are never returned, only `"set": true` |
| `POST /api/settings/wifi` | when set | SSID + password, applied as described below |
| `POST /api/settings/mqtt` | when set | host, port, user, password; restarts the MQTT client without reboot |
| `POST /api/settings/p1` | when set | baud rate from a list (115200 = DSMR 4/5, 9600 = DSMR 2/3, 7E1); UART re-initialised without reboot, logged |
| `POST /api/settings/tcp` | when set | TCP port 1024-65535, not 80; listener and mDNS record restarted, clients dropped |
| `POST /api/settings/updates` | when set | automatic updates on/off, channel |
| `POST /api/password` | when set | set, change or remove (current password required when one exists) |
| `POST /update/check` | when set | existing update check; result visible in the status |

All state-changing requests are POST. Every handler validates input (lengths, ranges, character sets) and answers with `{ok:true}` or `{ok:false,error:"..."}`.

## Authentication

- **Hash:** PBKDF2-HMAC-SHA256 (mbedTLS, already in the core), 16-byte random salt, 8000 iterations (about 100 ms on the C3, only at login), stored as salt+hash in NVS. The plain password is never stored, logged, echoed or placed in any JSON. Constant-time compare.
- **Session:** random 128-bit token (`esp_random`), cookie `sid; HttpOnly; SameSite=Strict; Path=/`, 15 minutes idle expiry, at most 3 sessions (oldest dropped). Sessions are RAM only (a reboot logs everyone out).
- **CSRF:** every POST must carry the header `X-CSRF` with the token from `GET /api/session` (per session; with no password a per-boot token). A cross-site page cannot read that token (no CORS headers are sent) nor send the custom header without a preflight, which fails. The `Origin` header, when present, must match the `Host`.
- **Rate limit:** a failed login adds to a global counter (a kit has a single owner, so no per-IP table). After 5 failures within 10 minutes every login attempt is delayed by 30 s, doubling per further failure up to 10 min; the counter resets on success. Each failure and each lockout is an event log warning (#11), without the entered value.
- **No password set:** the UI shows a persistent notice: anyone on the local network can change the settings, set a password to prevent that. README and the UI state that traffic is plain HTTP and that the password should not be reused elsewhere.
- **Forgotten password:** factory reset (button 5 s) erases the `web` namespace together with WiFi, config, `ota` and `time`, so the kit is back at the default (no password).
- Serial output: the boot banner no longer prints the MQTT password.

## WiFi change without losing the kit

1. `POST /api/settings/wifi` validates, answers `202` right away (the IP may change) and stores `{old creds, new creds, state=trying}` in NVS `web`.
2. From `loop()`: disconnect, `WiFi.begin(new)` with a 20 s timeout.
3. **Success:** commit the new credentials, clear the state, log with the new IP; mDNS `diy_smartmeter.local` keeps working. The page tells the user to reconnect at the new address.
4. **Failure:** reconnect with the old credentials, record `wifi_change: failed (reason)` for the status and the event log. If the old network is gone too, start the WiFiManager portal as the existing flow does.
5. A reboot or power loss in step 2 leaves `state=trying` in NVS; the next boot tries new, then old, then the portal, so the kit is never unreachable without a way back.

## TCP port, baud rate, MQTT

- **TCP port:** `tcpServer.end()`, drop clients, `begin(newPort)`, update the mDNS `p1data` service, log. Old port stops answering. The port is part of `/api/status`.
- **Baud rate:** `Serial1.end()` and `begin()` with the matching framing, P1 buffer cleared, logged; stored so a reboot keeps it. A value outside the list is rejected.
- **MQTT:** destroy and re-init the client with the new config; an empty password in the request keeps the stored one. MQTT `last error` and `last publish` are tracked in the existing event handler for the status.

## Testing

- Host test (`tests/web_logic_host_test.cpp`): input validation (port, baud, SSID/password length), rate-limit schedule, CSRF/Origin check, constant-time compare, JSON error shapes. The logic lives in `WebLogic.h/.cpp` without Arduino dependencies; PBKDF2 stays a thin wrapper over mbedTLS (on the kit).
- On a kit: first-use without password (settings change without login, notice visible), set password (login needed, crafted `curl` POST without session/CSRF is refused), 5 wrong attempts delayed, WiFi change to a good and to a wrong network (rollback), port change checked with `nc`, baud change, update button, factory reset, phone screen, page works with no internet.

## Out of scope

HTTPS, multiple users, remote access, app-side signature support, #12 (second MQTT server: the MQTT form gets it there).

## Steps

1. `WebLogic` (validation, rate limit, CSRF) and its host test.
2. `WebUi.h` (self-contained dashboard + settings) and `GET /api/status`, `/api/session`.
3. Auth (PBKDF2, sessions) and the settings endpoints (MQTT, P1, TCP, updates, password).
4. WiFi change with rollback.
5. Factory reset additions, README, CHANGELOG.
