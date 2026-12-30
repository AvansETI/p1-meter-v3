# Changelog

All notable changes to the firmware are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
Versions are `YEAR.MONTH.N` (calendar month of the release, `N` counts up within a month);
the git tag has the same name without a `v`.
A beta of an upcoming release is `YEAR.MONTH.NbM` (for example `2026.12.1b13`) and has its own top entry
(`## [2026.12.1b13] - date`) with only what changed since the previous beta. A release has no entry of its own:
it is tagged on the commit of its approved beta, so the newest beta entry stays on top, and the release notes are
the entries of all betas of that release put together. A beta is older than its release: `2026.12.1b13` < `2026.12.1`.
New versions always go out as a beta first; see `docs/releasing.md`.

## [Unreleased]

## [2026.12.14b11] - 2026-12-30

### Fixed
- The update check after an update is no longer skipped and postponed by 24 hours.

## [2026.12.14b10] - 2026-12-30

### Added
- Dashboard: a tooltip with time and value on both charts, with the mouse or a finger.

### Changed
- Dashboard: return delivery is green instead of orange.

## [2026.12.13b15] - 2026-12-28

### Added
- TX power levels 2, 13, 15, 16.5, 18 and 20 dBm; "Adapt TX power to signal" uses all of them. From 16.5 dBm an
  external USB power supply is advised. Every brown-out lowers the maximum by one step, until the TX settings are
  saved.

### Fixed
- An update check or download no longer changes the TX power (it went up to 11 dBm when the kit sent with less).

## [2026.12.13b14] - 2026-12-28

### Added
- The Settings page can scan for WiFi networks, so the name does not have to be typed.

### Fixed
- The download of an update starts in the first pause between telegrams, instead of trying again only every
  30 seconds.
- The message after changing the WiFi network shows the name of the kit instead of `diy_smartmeter.local`.

## [2026.12.13b13] - 2026-12-28

### Added
- The graphs keep their history over a restart with the Restart button or a firmware update (not without power).
- After such a restart the time is known at once, without waiting for NTP.

### Fixed
- With "Adapt TX power to signal" on, the greyed-out TX power list shows the power in use.
- A change of the network settings no longer counts as a lost connection, so the TX power does not go up to
  11 dBm for 10 minutes.

## [2026.12.13b12] - 2026-12-28

### Added
- The name of the kit can be changed under Network on the Settings page (mDNS `<name>.local` and the host name
  the router sees).

### Changed
- The mDNS name of the kit is now `p1-meter.local` (was `diy_smartmeter.local`). Update bookmarks and
  integrations that use the old name.

## [2026.12.13b11] - 2026-12-28

### Changed
- On the Settings page the network settings are now between the WiFi and the MQTT settings.
- The web interface is stored and sent compressed, which saves flash.
- TLS connections use a 4 KB send buffer instead of 16 KB, which frees about 12 KB of memory per connection.
- MQTT over TLS trusts only Let's Encrypt instead of the full CA list, which saves flash. A server with a
  certificate from another authority still connects, with the warning "certificate not trusted".

## [2026.12.13b10] - 2026-12-28

### Fixed
- The Status page shows "paused for update" instead of "connecting" while MQTT is paused for a firmware update.

## [2026.12.13b9] - 2026-12-28

### Fixed
- The "Keep these settings" pop-up no longer stays open when requests to the kit hang: they now time out, the pop-up says when the kit does not answer, and it can be closed (#160).

## [2026.12.13b8] - 2026-12-28

### Added
- Choose DHCP or a fixed IP address in the settings, together with the DNS servers. A change of address is undone after 2 minutes unless it is confirmed on the new address (#160).
- The Status page shows the MQTT QoS in use.
- The Status page shows the DNS name of a connected TCP client behind its IP address, when the DNS server knows it (#158).
- With "Adapt TX power to signal" off, choose 5, 8.5 or 11 dBm as transmit power (#156).

### Changed
- About 6 kB more free memory: a smaller MQTT input buffer and one telegram buffer instead of two (#154).

## [2026.12.13b7] - 2026-12-28

### Changed
- The Status tab shows the current WiFi transmit power below the WiFi line (#149).
- The kit keeps the last 20 events in memory instead of 40, to save memory (#149).

## [2026.12.13b6] - 2026-12-28

### Fixed
- Update checks and MQTT over TLS failed for lack of memory: the buffer for telegrams that wait to be sent
  now only takes memory while it has something to keep (#144).
- MQTT is paused during an update check and download, and waiting telegrams are sent before the restart into
  the new version (#144).

## [2026.12.13b5] - 2026-12-28

### Added
- Status page and `/api/status` show the free memory and the largest free block; a failed update check or
  download and the fallback to plain MQTT log them (#144).

### Fixed
- No false "OTA gap" warnings with a meter that sends every 10 seconds (#144).
- The page says "Waiting for the kit" instead of "The kit is restarting" while the download runs (#144).

## [2026.12.13b4] - 2026-12-28

### Added
- "Reconnect" button for MQTT on the Status page (`POST /api/mqtt/reconnect`): connects at once, to the primary server and with TLS first; waiting telegrams are kept (#141).

## [2026.12.13b3] - 2026-12-27

### Added
- Timed telegrams are kept on the kit (48 KB, about 10 minutes) until the broker has acknowledged them, and are sent in order after an outage. Setting "Delivery" (at least once, default, or once); `/api/status` has `mqtt.queued`, `dropped`, `untimed` and `last_ack_s` (#14).

### Changed
- The WiFi TX power follows the signal strength (5, 8.5 or 11 dBm, with hysteresis), with full power after a failed or lost connection. Setting "Adapt TX power to signal" (default on); `/api/status` has `wifi.tx_power_dbm` and `wifi.rssi_avg` (#130).
- Sends that would follow each other directly (event log upload, periodic update check) are spaced at least 250 ms; the log upload also waits after a TLS handshake or update check (#130).
- The remote event log shows public server IP addresses (NTP, MQTT, DNS). Private addresses, the kit's own IP and gateway, MAC addresses and the WiFi name are still hidden (#126).

### Fixed
- Event log messages were cut off at 95 characters (the TLS fallback warning lost the port). The limit is 159 and a longer message ends in `...`; long messages put the server name last (#126).

## [2026.12.13b2] - 2026-12-27

### Changed
- MQTT with TLS: the kit tries a TLS connection 3 times, 5 s apart, before it falls back to plain MQTT (or marks the server failed), instead of falling back after 45 s without a connection. The log shows `TLS attempt n/3 failed` and `/api/status` has `tls_attempt` per server (#127).
- The heavy start-up steps (update check, TLS handshake) follow each other: 1 s after the IP address and at least 1 s apart, also after a WiFi reconnect. A periodic update check does not start during an MQTT handshake and MQTT does not reconnect during an update (#127).

### Fixed
- The `OTA gap` warning no longer fires on every normal telegram after a very short gap (a few ms, two telegrams handled back to back) became the reference interval; only gaps of 0.5-60 s count as a rhythm (#129).

## [2026.12.13b1] - 2026-12-11

### Changed
- Dashboard: both charts show the last 24 hours on the same time axis. The energy bars are per hour instead of per quarter of an hour, and the power chart shows the average net power per 2 minutes (before: 36 one-minute snapshots). The history is kept in memory only, needs a synchronised clock and starts empty after a restart.
- `/data`: `quarters` is replaced by `hours`, and `power` is new.

## [2026.12.12b12] - 2026-12-09

### Changed
- Meter data: the "Check for meter" button is hidden while a meter is connected instead of disabled.
- Status: the uptime counts up every second instead of only at each status refresh.
- Settings: a Save button is only enabled when its form differs from the stored settings, and is disabled again after a successful save (#112).

### Fixed
- Settings > Automatic updates: switching the release channel showed "Saved." without saving. The beta warning shared the message class, so a save wrote "Saved." into it and replaced the warning. The warning has its own class now, and an old "Saved." disappears as soon as a field is edited (#109).
- The "Release notes" link sat in the Meter data table instead of the Status section; it now stands next to the firmware version under Status (#109).

## [2026.12.12b11] - 2026-12-09

### Added
- Status shows a "Release notes" link next to the firmware version: the release page of the running release on the stable channel, the releases list (betas included) on the beta channel (#109).

## [2026.12.12b10] - 2026-12-09

### Changed
- The published P1 telegram no longer contains the meter equipment identifiers (`0-0:96.1.1` and `0-n:96.1.0`); the meter type stays recognisable (#99).
- The published telegram now holds the 20 s mean of the instantaneous values (power, voltage, current); counters stay the last reading. The CRC is recalculated, telegrams with a wrong CRC are counted on the status page (CRC errors / telegrams) and still used for the means; CRC errors are logged as one warning per 24 h with the counts (#100).
- NTP sync interval for stable clocks: `1 s / drift` between 300 s and 6 h (was `2 s / drift`, 300 s to 1 h), so a kit with a stable clock asks an NTP server every 6 hours instead of every hour. Until the first drift estimate the interval is 900 s. A kit is "not synchronised" after at most 8 h (was 6 h) without a good sync. The 5 s accuracy requirement still holds (#104).

## [2026.12.12b9] - 2026-12-08

### Changed
- Remote log: "WiFi connected", "Start-up: ... stored WiFi ..." and "WiFi change to ... requested" are now published too, with the WiFi name replaced by `<wifi ssid>` and the IP address by `<ip>`. The local log and log page show the real name, and the stored WiFi name now appears between the brackets at start-up (#96).

## [2026.12.12b8] - 2026-12-08

### Fixed
- Settings: the "Remote log" level was never saved or shown correctly (duplicate element id with the log viewer's level filter), so the remote log stayed on warning and only the start-up message reached MQTT. Removed the temporary diagnostic log line of b7 (#91).

## [2026.12.12b7] - 2026-12-08

### Added
- Status page: the "Last status" column of the MQTT server table shows the latest event per server (`logged in`, `telegram sent`, `disconnected`) with its age, and updates without reloading (#90).
- Temporary diagnostic (#91): a local-only log line per remote log publish attempt (level, length, enqueue result), to find why only the start-up message reaches MQTT.

## [2026.12.12b6] - 2026-12-08

### Added
- Status page: "Restart" button (with confirmation) that restarts the kit; `POST /api/restart` needs the password when one is set. The restart is written to the event log.

## [2026.12.12b5] - 2026-12-08

### Added
- Remote event log (#82): events are published on the data topic as `{"log":{"signature","level","message","uptime_ms","timestamp","fw"}}` (QoS 0, rate limited, data first). Level is a setting (default warning, web interface "Remote log"); the reset reason is always sent after start-up. Messages never contain secrets, the WiFi name or IP addresses. See `docs/design/2026-12-08-remote-log.md`.

## [2026.12.12b4] - 2026-12-08

### Changed
- Status page: the MQTT table column "Last error" is now "Last status"; the P1 line shows the time of the last telegram (its age while the clock is not synchronised) and the baud rate moved to the DSMR version line.

### Added
- Status page: "Next publish" counts down to the next MQTT publish; `/api/status` reports `mqtt.next_publish_s`.

## [2026.12.12b3] - 2026-12-08

### Added
- `GET /logging` has the running `firmware_version` (#11).
- Logging tab: a Download button saves the shown events as `kit-log.json` for a support request (#11).

## [2026.12.12b2] - 2026-12-07

### Changed
- Start-up on a weak supply (USB only, no buffer capacitor, hardware v3.0 on a DSMR 2.x meter that gives no power): the WiFi transmit power is 11 dBm instead of 19.5 dBm, also while connecting, and the WiFi start waits 1.5 s after the start-up led. A brown-out is still logged at the next start. (#80).

## [2026.12.12b1] - 2026-12-07

### Added
- MQTT over TLS per server (setting "Encrypt (TLS)", default on, port 8883). The certificate is checked; a certificate problem is a warning and the kit stays connected, with the reason in the status and the log. With "Fall back to plain MQTT if TLS fails" (default on, plain port 1883) the kit uses plain MQTT when TLS cannot be made and retries TLS later. The status page and `/api/status` show the TLS state and the port in use (#76).

### Changed
- The default MQTT port is 8883 (TLS). An existing configuration of the default host `mqtt.sendlab.nl` (port 11883 or 1883) is migrated to TLS on port 8883 once; other hosts and the secondary server stay unencrypted. With TLS on the kit waits for the network time before it connects (at most 10 minutes, then plain when the fallback is on). Downgrade: an older firmware reads port 8883 and connects without TLS, so set the port again or reset the settings (#76).

## [2026.12.11b5] - 2026-12-05

### Added
- A new kit (no baud rate set) searches for the meter by itself, 30 s after start-up and then every 10 minutes until a telegram is read; the baud rate is then saved. "Not set (search automatically)" is a choice in Settings. Kits that already have a baud rate are unchanged (#58).

### Changed
- "Check for update now" and "Install update" always work, also within 24 h after a brown-out; only the automatic check stays blocked (#71).
- The update block after a brown-out says to check the power supply (#68).
- DNS servers are empty by default, so the kit uses the ones from DHCP. Values saved on the settings page are kept (#66).

## [2026.12.11b4] - 2026-12-04

### Changed
- Web interface dashboard: the power chart is one net line (delivery positive, return delivery negative) and the energy per quarter is one chart with delivery as bars above and return delivery as bars below a visible zero line (#54).

## [2026.12.11b3] - 2026-12-04

### Fixed
- A kit on a beta can go back to the previous stable release over the air with the buttons on the status page (#50).
- TCP Listen Server: a client that had gone away stayed in the client list. Data sent by a client is now read and dropped, and TCP keep-alive (probe after 30 s of silence, gone after about 45 s) detects clients that vanished without closing the connection.

### Changed
- Status page: the Network section shows the gateway and the DNS servers in use (`wifi.gateway` and `wifi.dns` in `/api/status`).
- WiFi configuration portal: it only asks for the WiFi network now. The MQTT server (primary and secondary), baud rate and update settings fields and the EMON ID text are removed; these are set on the Settings page of the web interface and the EMON ID is shown on the Status tab. Existing settings are kept, a new kit starts with the defaults (default MQTT server, 115200 baud, automatic updates on, channel stable).

## [2026.12.11b2] - 2026-12-04

### Changed
- Status page: the TCP data port has its own heading "TCP Listen Server" with a table of the IP addresses of the connected clients (`tcp.list` in `/api/status`).
- Status page: checking for updates on the beta channel says "No new beta available" when the newest version is a release.

## [2026.12.11b1] - 2026-12-04

### Changed
- Status page: the MQTT "Server" and "Connection" rows are removed (the table of both servers shows the details) and the Updates row no longer repeats the download progress, which is shown under the buttons.
- Status page: green status messages (for example "Time synchronised") disappear after one minute.
- Status page: after a firmware update the page reloads by itself, so the new page is loaded.

### Fixed
- Status page: after an update the message "The kit is restarting..." could stay forever. The status poll now has a timeout, so it keeps polling and reports the result.

## [2026.12.10b4] - 2026-12-04

### Added
- Two MQTT servers with automatic failover (#12): an optional secondary server (configuration portal and web settings page). The kit publishes to one server at a time, switches when the active one is unreachable (under 60 s), returns to the primary when it is back, and logs every switch. The status page and `/api/status` show the active server and the state of both; credentials are never shown. Without a secondary server nothing changes.

## [2026.12.10b3] - 2026-12-04

### Added
- Status page: a "Check for meter" button (#48) for a kit that has no meter connected (no telegram yet, or none for 60 s). The P1 UART then listens 20 s at each baud rate of the DSMR specs in turn (115200 baud 8N1 for DSMR 4 and 5, 9600 baud 7E1 for DSMR 2 and 3), starting at 115200, 4 steps (115200, 9600, 115200, 9600), until a telegram is read. The page shows "Searching..." with the baud rate being tried. That baud rate is saved; without a telegram the configured baud rate is restored. The button is disabled while a meter is connected or the search runs, and enabled again when no meter was found. `POST /api/p1/scan`; `/api/status` has `p1.connected` and `p1.scan`.

### Fixed
- Status page: after "Install" the message "update started" stayed on screen, also after the kit had restarted. It now follows the update ("Updating: ...", "The kit is restarting...") and ends with "Updated: the kit now runs <version>" or the reason it failed.
- Status page: after "Check for update now" the message "check queued" stayed on screen. It now shows the result: "Check succeeded: <version> is the newest in the <channel> channel, you are up to date", the available version, or why the check failed.

## [2026.12.10b2] - 2026-12-04

### Fixed
- The configuration portal (network "MNEXT EMON Config") was not visible on a LOLIN C3 Mini, also not with 2026.12.9, so a kit without stored WiFi stayed on the blue led. The portal now uses the standard WiFi rates and a transmit power of 8.5 dBm; the normal settings (no 802.11b, default power) apply again once the kit is connected.

## [2026.12.10b1] - 2026-12-04

Firmware V2.12 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1), first beta of 2026.12.10.

### Added
- OTAP regime with numbered beta versions (#24). A beta is `YEAR.MONTH.NbM` (for example `2026.12.1b13`),
  published as a GitHub pre-release, signed like a release. `OtaVersion` parses and compares betas
  (`2026.12.1b9` < `2026.12.1b10` < `2026.12.1` < `2026.12.2b1`). A rolled back beta blocks that beta and older
  ones, not the next beta.
- Release workflow: a final release is only built and signed when the newest beta of that release was approved
  (workflow **Approve beta**, environment `acceptance`) and the tag points at the same commit as that beta. The
  release notes name the approved beta, the date and the approver. A beta updates `beta.json` only.
- Data tab shows the update channel next to the firmware version.
- Status page: the update channel, the newest version in that channel, and an "Install" button (`POST /update/install`) that is only enabled when a check found a newer version.
- Status page: "Sync time now" now reports whether the synchronisation succeeded (time and offset), or that it was not confirmed within 20 s.

### Changed
- WiFi power save (modem sleep) is off. With it on, a kit lost its MQTT connection every few minutes and DNS and NTP answers came late. The average WiFi current is higher without power save. A kit that is powered from a DSMR 4.2.2 meter (100 mA) has little margin; with a 5 V adapter or USB this is not an issue (see `hardware/docs/verification.md`).
- "Check for update now" only looks in the selected channel and shows the version found; it no longer installs by itself (the automatic check still does).
- The update channel `prerelease` is now `beta`; kits that stored `prerelease` keep working. The site publishes
  `beta.json` and, for kits up to 2026.12.9 (which cannot read a beta version), a `prerelease.json` that is a copy of `stable.json`. On the `stable` channel a
  beta in the manifest is refused.
- The web interface warns that a beta is a test version that has not been approved yet.

## [2026.12.9] - 2026-12-04

Firmware V2.11 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Added
- Status page: a counter of the telegrams received since start, and the brand and model of the smart meter, read from the identification line of the telegram (for example "Iskra ME382-1003"). `GET /api/status` has `p1.telegrams`, `p1.meter_brand` and `p1.meter_model`.
- Dashboard: the time on the x-axis of all charts, and bars per quarter of an hour for delivery and return delivery (both tariffs added up), 24 hours. The quarter history lives in RAM, so it starts empty after a restart; the quarter in which the kit started and quarters with missing telegrams stay empty. `GET /data` has `sample_unix` and `quarters`.
- The web interface says "delivery" and "return delivery" instead of consumption and production.

### Fixed
- Data tab: the DSMR version and timestamp now say "not reported by the meter" when the meter does not send them (DSMR 3.0 and older), instead of "-".
- Status page: a meter that does not send the DSMR version field (DSMR 3.0 and older) showed "unknown (no telegram yet)" although telegrams came in. It now says that the meter does not report a version.

## [2026.12.8] - 2026-12-03

Firmware V2.10 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Fixed
- After an update the kit looked for the next version only after 24 h or more: the start-up check
  was skipped because the new image was not verified yet, and nothing replaced it. The check now
  follows 30 s after the verification.

## [2026.12.7] - 2026-12-03

Firmware V2.9 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Added
- Web interface: the status moves to its own **Status** tab (between Dashboard and Data), grouped
  under Device, Network, MQTT, Meter data, Time and Updates. It now shows the MQTT server
  (`host:port`) and the DSMR version of the meter.
- Web interface: button **Sync time now** (`POST /api/time/sync`).
- The start-up log line names the reset reason (for example `reset reason 3 (software restart)`);
  the reasons are listed in the firmware README.
- A 2 s start-up delay as the very first action of `setup()`, while the led runs through 256 colours.

### Fixed
- The manual update check ("Check for update now") no longer waits for the 5 minute minimum
  interval or the failure backoff; the verify and brown-out rules still apply.

## [2026.12.6] - 2026-12-03

Firmware V2.8 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Fixed

- Update rollback: a version that was rolled back is no longer blocked for ever. The kit tries it again automatically after 24 h (at most three rollbacks of the same version), and the "Check for update" button installs it again at any moment. A version that works clears the record.
- First start after an update with a stored WiFi network: no configuration portal and no restart (that rolled the update back at once). The kit keeps trying to connect for the whole verification period, which is now 15 min (was 5 min), and only then rolls back. Each failed attempt is logged with the WiFi reason code.
- WiFi after a restart, for instance right after an update: the kit now tells the router that it disconnects before it restarts (update, failed WiFi change), and a failed connection is tried three times (20 s each) before the configuration portal opens. Before, one failed attempt opened the portal and the update was rolled back because the kit never reported in.
- LittleFS is no longer formatted at the first failed mount (that erased the configuration); it is tried three times first.

### Added

- Start-up diagnostics in the log: whether the NVS, the stored WiFi network and the configuration file are there. When the kit ended up in the portal, the reason (stored WiFi yes/no, last WiFi disconnect reason code) is saved and logged at the next start. If the kit was configured before but no WiFi is stored, it waits and reads again before opening the portal.

## [2026.12.5] - 2026-12-02

Firmware V2.7 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Changed

- NTP: the server name is resolved first and the SNTP client is given the IP address (logged as "NTP server X is a.b.c.d"); a failing lookup is logged as such and counts as a failed attempt. In the background the lookup runs in its own task, so a slow DNS server does not block the P1 reading.
- Faster NTP retries: an attempt counts as failed after 5 s (was 30 s) and the retry delay after a failed sync is 5 s, 10 s, 20 s, 40 s, 80 s, 160 s, then 300 s (was 15 s up to 300 s). The clock is set soon after the network starts working.
- Web interface: tabs. The default page (Dashboard) shows the status and the charts; the tabs Data (latest meter values), Logging (event log with level filter, refreshes every 5 s) and Settings hold the rest. The tab is kept in the URL (`#data`, `#logging`, `#settings`).

## [2026.12.4] - 2026-12-02

Firmware V2.6 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Changed

- DNS servers: default 8.8.8.8 (primary) and 1.1.1.1 (secondary) instead of the ones from DHCP, because the router's resolver was slow or failing in the first minutes after start-up. Both can be changed on the settings page; leave both empty to use the DHCP ones. Local host names (for example an MQTT server on the LAN) are not resolved by public DNS servers; mDNS is not affected. A factory reset restores the default.

### Added

- Status led: while the kit initialises (waiting for DNS, NTP and the first MQTT connection) the led blinks green, 1 s on and 1 s off. It stops at the first MQTT connection, or after 2 minutes if MQTT is not reachable. The fixed 3 s green light at start-up is replaced by this.
- Status led brightness raised from 32 to 128 (of 255).

## [2026.12.3] - 2026-12-02

Firmware V2.5 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Changed

- Install page: a drop-down chooses between the newest stable and the newest beta (shown only when a beta is newer than the release). Choosing a beta shows a warning that a bad build may need a USB re-flash. The page publishes `manifest-stable.json` and `manifest-beta.json`; `manifest.json` stays the stable one.
- Web interface: the update channel drop-down reads stable and beta (was stable and prerelease), with a warning for beta.
- Start-up order: after WiFi the kit first waits until DNS resolves (at most 10 s), then sets the clock over NTP (3 servers in turn, 5 s each), and only then runs the update check, MQTT and the web server. Without answers it starts anyway and keeps retrying in the background.
- `GET /logging`: every event has a local `timestamp` (ISO 8601 with UTC offset) next to `uptime_ms`, also events from before the first NTP sync once the time is synchronised.
- The WiFi configuration portal access point is now called `MNEXT EMON Config` (was `ETI EMON config`).

### Fixed

- Time sync: the drift estimate ignores the sync right after a step and any interval shorter than 5 min. Before, a 9 ms offset 12 s after the first (stepped) sync gave a drift of about 800 ppm, which shortened the sync interval and the time the clock counts as synchronised.
- Status page: the Emon ID is on the same line as its label (the Copy button no longer pushes it down).

## [2026.12.2] - 2026-12-02

Firmware V2.4 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Added

- NTP time sync with drift monitoring (issue #13). ESP-IDF SNTP with three servers
  (default `pool.ntp.org`, `time.google.com`, `time.cloudflare.com`) and a time zone (default
  `Europe/Amsterdam`) in NVS namespace `time`. The offset is measured at each sync (step from 1 s,
  slew below), the drift is estimated and the interval adapts between 5 and 60 min (+-10 % jitter).
  Failed syncs retry with backoff on the next server. The time counts as synchronised only after a
  good sync that is not older than the maximum age (at most 6 h, shorter with more drift).
- `timestamp` (local ISO 8601), `unix` and `time_synced` in `GET /data`, `timestamp` and `time_synced`
  in `GET /logging`, the `time` object in `GET /data`, and a Time block with a running local clock
  on the dashboard. Without sync the timestamps are omitted (MQTT keeps QoS 0 and no `timestamp`).
- Build flag `TIMESYNC_SIMULATED_DRIFT_PPM` to test the adaptive interval, and a host test
  (`tests/time_sync_host_test.cpp`).

- JSON API for status and settings (issue #9): `GET /api/status`, `/api/session`, `/api/settings`,
  `POST /api/login`, `/api/logout`, `/api/settings/mqtt|p1|tcp|updates` and `/api/password`. Optional
  web password (none by default; PBKDF2-HMAC-SHA256 in NVS namespace `web`), sessions, `X-CSRF`
  header and Origin check on every POST, and a login rate limit. MQTT, baud rate and TCP port
  change without a reboot. Host test `tests/web_logic_host_test.cpp`. The settings page follows.
- WiFi change from the web interface with rollback (issue #9): `POST /api/settings/wifi` answers
  `202` at once, tries the new network for 20 s without blocking `loop()`, goes back to the old
  one on failure and starts the WiFiManager portal when that fails too. The pending change
  survives a reset (NVS namespace `web`). `wifi_change` result in `GET /api/status`.
- New config key `tcp_port` (default 3141; older configs keep working), used for the TCP data
  server and the mDNS `p1data` service.

### Changed

- `POST /update/check` needs the web password (when set) and the `X-CSRF` header; the old dashboard
  button lacks the header until the new page lands. The answer has `ok`.
- Factory reset also erases the NVS namespaces `web`, `ota` and `time`.
- The boot banner on the serial output no longer prints the MQTT password.
- `configTime()` and the fixed one-hour SNTP interval are replaced by `TimeSync`; sync is paused
  while an OTA download runs.

## [2026.12.1] - 2026-12-02

Firmware V2.2 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Added

- Automatic over-the-air updates (issue #7). The firmware checks `stable.json` or `prerelease.json`
  on GitHub Pages after WiFi is up and before MQTT starts (5 s budget) and every 24 h plus 0-6 h,
  downloads in small steps while P1 reading and MQTT continue, verifies SHA-256 and the Ed25519
  signature over the new slot before switching to it, and rolls back to the previous image when
  the new one has no WiFi and no P1 or MQTT data within 5 min. Protected by a 5 min minimum
  between checks, a backoff after failures (the next check follows the backoff, not the 24 h
  schedule), no update within 24 h after a brown-out (also after a power-on reset within 10 min
  of one), no check or download while the running image is not verified yet, a limited
  TX power and a verified TLS connection (ISRG Root X1, GTS Root R1). The manifest and signature
  files are read with a hard size cap and deadline.
- Release workflow publishes `stable.json` and `prerelease.json` (under `/ota/` and in the site
  root) with absolute https URLs; `ota/latest.json` is replaced by them.
- Portal settings "Automatic updates (on or off)" and update channel, `POST /update/check` and a dashboard
  button, the `ota` object in `GET /data`, and `OTA ...` entries in the event log.
- Build flag `HW_REVISION` (default `v3.0`) for the hardware revision check.

### Notes

- Kits flashed with V2.0 have no OTA client and must be reflashed once over USB or the web flasher.

## [2026.12.0] - 2026-12-02

Firmware V2.1 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Added

- New attribute `timestamp` in the MQTT payload: the Unix time (UTC, whole seconds) at which the
  P1 telegram was received, taken from NTP (`pool.ntp.org`, `time.google.com`). The attribute is
  omitted while the time is not synchronised yet.
- The firmware reports its release version in the start-up log entry and as `firmware_version` in `GET /data`.

### Changed

- Messages with a `timestamp` are published with QoS 1, messages without with QoS 0.
- The MQTT client switched from PubSubClient to the ESP-IDF MQTT client (part of the esp32
  core; no extra library). It runs in its own task and reconnects every 60 s by itself.
  The unused subscription to the own topic is dropped.
