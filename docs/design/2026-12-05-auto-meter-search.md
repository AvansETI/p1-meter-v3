# Automatic meter search (#58)

Status: proposed. Builds on #48 (`2026-12-04-meter-search.md`) and #9 (web interface).

## Problem

A new kit has `P1_BAUDRATE` 115200. On a DSMR 2/3 meter (9600 baud, 7E1) it stays silent until someone opens the web
interface and presses "Check for meter".

## Decisions

| Topic | Decision |
|---|---|
| Empty value | `P1_BAUDRATE = ""` in the configuration means "no meter found yet". It is the default for a new configuration (first start, factory reset) in `setup()` and in the portal/config JSON. `readAppConfig()` keeps `"115200"` as the fallback for a file that has no `P1_BAUDRATE` key, so kits that already have a configuration are unchanged. |
| Effective rate | A helper `p1EffectiveBaud()` returns `atol(p1_baudrate)`, or 115200 when empty. All current `atol(app_config.p1_baudrate)` uses (UART start, `/api/status`, `/api/settings`, log lines) go through it, so a DSMR 4/5 meter works at once without a search. |
| When it starts | Only while the value is empty, `WEB_P1_AUTOSCAN_DELAY_MS` (30 s) after start-up, and only when all hold: WiFi connected, not in the WiFi portal, no OTA state other than idle, no search running, and no meter connected (`webP1MeterConnected()`, the rule of the button). The check is a new `p1AutoScanStepper()` called next to `p1ScanStepper()`, no extra task. |
| Search | Exactly #48: 115200 first, 4 steps of 20 s, first complete telegram wins and is saved (one flash write); after that the value is no longer empty, so the automatic search never runs again. |
| Failed search | **Repeat every 10 minutes** (`WEB_P1_AUTOSCAN_RETRY_MS`) while the value stays empty, because a kit is often powered on before it is connected to a meter. Each run is 80 s of UART restarts, no flash writes, and the log gets one line per run (no per-step spam beyond the manual search lines). Between runs the UART listens at 115200, so a meter connected later is read at once, also without a search. A telegram read at 115200 outside a search saves 115200 and stops the automatic search too. |
| Existing kits | Out of scope: a configuration that already has a baud rate never searches by itself (no "telegram ever read" flag). Those kits keep the manual button. |
| Settings | `POST /api/settings/p1` accepts `baud` 115200, 9600 or `null`/`0` (= not set, search automatically); `GET /api/settings` returns `p1.baud` 0 for empty. The Settings select gets "Not set (search automatically)"; the status page shows "no meter found yet, searching" instead of a baud rate while empty and no telegram was read. The WiFiManager portal has no baud field today, so nothing changes there. Setting empty again makes the kit search again. |
| Status | `p1.scan` gains `auto` (true while an automatic run is active) and `p1.baud_set` (false while empty). |
| Log | "Automatic meter search started (no baud rate set)" and the result ("found at N baud, saved" / "none, next try in 10 min"), logged like the manual search. |
| Interference | An automatic run stops without a result when a meter is connected meanwhile (a telegram is read) or OTA starts; the manual button during an automatic run answers 409 "the meter search is already running", as today. |

## Changes

- `sm-esp32c3.ino`: default empty, `p1EffectiveBaud()`, `p1AutoScanStepper()`, `p1ScanFound()` also for a telegram read at the default rate, status/settings JSON, `POST /api/settings/p1`.
- `WebLogic.h/.cpp`: `webValidBaud()` accepts 0 (not set) for the settings endpoint; constants for delay and retry; a pure function `webP1AutoScanDue(...)` for the decision.
- `WebUi.h`: select option, status text, scan message for the automatic search.
- Tests: `web_logic_host_test` for `webValidBaud(0)` and `webP1AutoScanDue` (delay, retry interval, empty vs set, meter connected, OTA, portal).
- CHANGELOG, `2026-12-04-meter-search.md` gets a pointer to this design.

## Acceptance (device)

Factory reset on a 115200 meter finds and saves 115200 with no user action; on a 9600 meter within 30 s + 80 s; with no meter it searches every 10 min without reboots; a kit with a saved baud rate does not search after the update; setting empty restarts the search.
