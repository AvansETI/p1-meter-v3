# Meter search: "Check for meter" (#48)

Status: implemented in 2026.12.10b3 (written after the first build; the behaviour below is what the issue asks for).

## Problem

The P1 UART runs at one fixed baud rate (Settings: 9600 or 115200). A kit with the wrong rate, or one that was just
connected to a meter, reads no telegrams and looks dead. The DSMR specs allow only two formats, so the kit can find the
right one itself.

## Decisions

| Topic | Decision |
|---|---|
| Formats | 115200 baud 8N1 (DSMR 4 and 5) and 9600 baud 7E1 (DSMR 2 and 3), as `p1_uart_begin_baud()` already does. Data line inverted as before. |
| Start | Always 115200, whatever is configured (`webP1ScanBaud(step)`: even step 115200, odd step 9600). |
| Step time | 20 s: DSMR 2 and 3 send a telegram every 10 s, so one telegram fits twice. DSMR 4 and 5 send every 1 s. |
| Steps | 4 (115200, 9600, 115200, 9600): at most 3 baud changes, 80 s. Constants `WEB_P1_SCAN_STEP_MS`, `WEB_P1_SCAN_STEPS` in `WebLogic.h`. |
| "Meter connected" | `webP1MeterConnected()`: a telegram was read and the last one is at most 60 s old (`P1_SILENCE_WARNING_MS`, the same limit as the "No P1 telegram" warning). |
| Success | The first complete telegram (`capture_p1()` true; telegrams under 24 characters are ignored as before) stops the search; the baud rate is written to the configuration like the Settings page does. If the rate equals the configured one nothing is written. |
| Failure | After the last step the configured baud rate is restored (UART restart, parser reset) and the result is `none`. |
| Concurrency | The search runs in the main loop (`p1ScanStepper()` every loop), no extra task. The UART is restarted at each step, the P1 parser state is reset. OTA steps keep working (an update only starts when no telegram is half read). |

## Interface

- `POST /api/p1/scan` (same auth and CSRF rules as the other POSTs): 202 started; 409 "a meter is connected" or
  "the meter search is already running". `POST /api/settings/p1` answers 409 during a search.
- `GET /api/status`: `p1.connected` (bool) and `p1.scan` = `{active, baud, step, steps, result}`; `result` is `found`,
  `none` or null (no search since start).
- Status page: button **Check for meter** under the meter data. Disabled when `p1.connected` or `p1.scan.active`;
  during the search the message is "Searching... listening at 115200 baud (DSMR 4 and 5), step 1 of 4"; at the end
  "Meter found at <baud> baud and saved." or "No meter found at 9600 or 115200 baud..." and the button is enabled
  again (no meter connected).
- Event log: `Meter search started`, `Meter search: listening at ... step n of 4`, `Meter found at ... baud, saved` or
  a warning with possible causes (cable, meter without P1 port, P1 port not enabled).

## Risks

- A telegram can only be recognised by its framing; garbage at the wrong baud rate that happens to look like a telegram
  (`/` ... `!`, at least 24 characters) would save a wrong rate. Unlikely; the user can run the search again or set the
  rate in Settings. A CRC check of DSMR 4/5 telegrams could be added later.
- The search takes the UART away from the configured rate for up to 80 s, so a connected meter's telegrams are missed
  in that time; that is why the button is disabled while a meter is connected.

## Test plan

Host tests (`tests/web_logic_host_test.cpp`): baud order, step count and total time, connected rule (never seen, at the
limit, over the limit). On a kit (the acceptance criteria of #48): meter at 9600 with the kit at 115200 and the reverse;
nothing connected (after 80 s "no meter found", configured rate restored, button enabled); button disabled with a
meter connected; the 409 answers.

The search also starts by itself for a kit without a baud rate: see `2026-12-05-auto-meter-search.md` (#58).
