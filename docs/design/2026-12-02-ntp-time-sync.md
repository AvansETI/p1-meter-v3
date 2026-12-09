# NTP time sync with drift monitoring and local timestamps (#13)

Status: proposed. Related: #8 (payload), #11 (event log), #9 (settings UI), #14 (QoS and buffering).

## Starting point (V2.1)

`configTime(0, 0, "pool.ntp.org", "time.google.com")` runs the lwIP SNTP client with its default one-hour
interval. `ntp_time()` returns the clock when it is after 2026-01-01, `p1_time` is set when a telegram has been
received, `datagram.timestamp` is omitted without it and QoS is 1/0. What is missing: drift measurement, adaptive
interval, a real "synchronised" state, retry/backoff, time zone, and local timestamps on `/data` and `/logging`.

## Decisions

| Topic | Decision |
|---|---|
| Structure | New `TimeSync.h/.cpp`. Pure logic (interval, max age, ISO formatting) has no Arduino/IDF dependency, so it is covered by a host test like `tests/ota_host_test.cpp`. |
| Client | (From 2026.12.5 the server name is resolved first, in a background task, and the SNTP client gets the IP address.) ESP-IDF SNTP (`esp_sntp`), poll mode, 3 servers (default `pool.ntp.org`, `time.google.com`, `time.cloudflare.com`), kept in NVS namespace `time` (`srv1..3`, `tz`) with these defaults. The web UI for them is #9; here only the storage and defaults. |
| Offset measurement | Override the weak `sntp_sync_time(struct timeval*)` hook: it is called with the NTP time before the clock is touched, so `offset = ntp - now` is measured first. Then step (`settimeofday`) when `|offset| >= 1 s`, otherwise slew (`adjtime`). **Spike first**: confirm the hook is overridable in the pinned Arduino core; fallback is a sync-completed callback that compares against an `esp_timer`-based clock estimate. |
| Clock | System clock = UTC. `TZ` env only used for the local strings. Zone names map through a small table to POSIX rules (default `Europe/Amsterdam` = `CET-1CEST,M3.5.0,M10.5.0/3`). Unknown name: log and keep the default. |

## Drift and interval

- At each sync: `drift_ppm = offset / seconds_since_previous_sync * 1e6` (only when the previous sync was a
  successful one, no step in between), smoothed (EMA 0.5), kept in RAM. Logged at info with the offset (#11).
- `interval = clamp(1 s / max(|drift_ppm|, 5 ppm), 300 s, 21600 s)`, then ±10 % random jitter, never above 6 h
  (changed in #104, see `2026-12-09-ntp-interval.md`). Typical C3 drift (tens of ppm) gives 6 h. Real drift of
  100 ppm gives 10 000 s; of 400 ppm 2500 s.
- `|offset| > 2 s` at a sync: one extra confirming sync after 10 s and the drift estimate is taken from this
  offset, so the interval shortens immediately. (An offset can only be seen at a sync; there is no way to
  trigger earlier.)
- Test build `-DTIMESYNC_SIMULATED_DRIFT_PPM=n` adds `n` ppm to the clock in software, to show the
  interval shortening and the 5 s bound holding (acceptance criterion).

## Failure, backoff and "not synchronised"

- A sync attempt that gets no answer within 5 s counts as failed (changed from 30 s in 2026.12.5): warning in the log,
  switch to the next server, retry after `min(5 s * 2^n, 300 s)` (+jitter); `n` resets on success.
- `synced = last_sync_ok && age <= max_age`, with `max_age = min(8 h, 4 s / max(drift_ppm, 50 ppm))`
  (margin 1 s under the 5 s requirement). Not synced at boot until the first success. Going unsynced and
  becoming synced again are logged. The compile-time/zero-clock check stays as an extra guard, but is no longer
  the only criterion.
- Unsynced: `timestamp` omitted from the MQTT payload, QoS 0 (already the V2.1 behaviour), `time_synced:false`
  in `/data` and `/logging`, and no local timestamp string.

## Timestamps

- MQTT: unchanged contract. `p1_time` is read when the telegram is complete and travels with that telegram, so
  #14 can buffer messages without losing the reception time. (#14 must store it with the buffered message.)
- `GET /data` and `GET /logging`: `timestamp` (local ISO 8601 with offset, e.g. `2026-12-02T14:03:20+01:00`,
  absent when unsynced), `unix` (UTC seconds, absent when unsynced), `time_synced` (bool); `uptime_ms` and all other fields stay. `/data` also gets
  `time: {zone, synced, last_sync (ISO), last_offset_ms, drift_ppm, interval_s, server}`.
- Status dashboard: a "Time" block showing the **current local time**, ticking every second, plus zone, sync
  state, last sync and last offset. The page reads `timestamp` and `unix` (UTC seconds, only when synced) from
  `/data` on each poll and advances the clock in the browser between polls (`setInterval`, 1 s), so it does not
  need a request per second; it re-aligns at each poll. When unsynced it shows "Time not synchronised" with the
  last sync (if any) instead of a clock. Added to the existing status block of the root page (next to firmware
  and update state).
- Event log entries in `/logging` keep `uptime_ms` and get no per-entry wall-clock time (the ring buffer would
  need 4 extra bytes per entry; can follow later if wanted).

## Power and loops

- SNTP runs in the lwIP task; the request is one UDP packet. Nothing blocks `loop()`. The sync is skipped while
  an OTA download is running and retried after it (OTA already caps TX power).
- The hook runs in the tcpip thread: it only stores the result in volatile fields and does one `settimeofday`/
  `adjtime`; logging happens from `loop()`.

## Tests

- Host test (`tests/time_sync_host_test.cpp`): interval clamp and jitter bounds, max age, backoff sequence,
  zone table, ISO formatting for winter (+01:00), summer (+02:00) and the DST switch days.
- On the kit (manual): NTP blocked by firewall (retries, warning, goes unsynced, QoS 0, keeps publishing);
  simulated drift build; 7-day run with the offset log; payload check against a reference clock.
- Consumer: feed a `timestamp` payload to `Example_Emon2Influx.py` (it ignores unknown attributes). It lives in the
  SmartMeter_DIY repo, not here; checked there, not changed.

## Out of scope

RTC, manual time setting (documented fallback: none, the kit stays unsynced), sub-second timestamps, the DSMR
timestamp in the telegram, the settings UI (#9).

## Steps

1. Spike: `sntp_sync_time` override and `adjtime` on the pinned core.
2. `TimeSync` logic + host test.
3. Wire into `setup()`/`loop()`, NVS settings, simulated drift build.
4. `/data`, `/logging`, status page; README and CHANGELOG.
