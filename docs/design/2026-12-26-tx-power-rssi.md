# WiFi TX power that follows the RSSI, and fewer bursts of sending (#130)

Status: approved by Arno (2026-12-26), to be built after #127. Related: #127 (TLS retries, spread start-up load, lists the
heavy start-up steps), #7 (OTA, caps TX power during a download), `hardware/docs/verification.md`.

## Problem

The kit is powered from the P1 port (max. 250 mA). The WiFi transmitter is the biggest variable load: the TX power
is a fixed 11 dBm (`WIFI_TX_POWER`, 8.5 dBm in the portal, 11 dBm during an OTA download), whatever the signal.
A kit close to the access point sends with far more power than needed, and bursts (several heavy sends directly
after each other) pull the 3V3 rail down together with that peak.

## Decisions (proposal)

| Topic | Decision |
|---|---|
| Levels | Steps of the ESP32-C3 API: 5, 8.5, 11 dBm (`WIFI_POWER_5dBm`, `_8_5dBm`, `_11dBm`). The ceiling stays 11 dBm; there is no step above it. |
| Input | `WiFi.RSSI()`, smoothed: moving average over the last 8 samples, one sample every 15 s while connected. |
| Rule | Pure logic `TxPowerPolicy` (`TxPowerPolicy.h`, no Arduino dependency): next level from the smoothed RSSI with hysteresis. Down: RSSI above -55 dBm for 3 samples gives 5 dBm, above -65 dBm gives 8.5 dBm. Up: RSSI below -70 dBm gives 11 dBm at once; below -62 dBm gives 8.5 dBm. A level is kept at least 60 s once connected (no flapping). Numbers are constants, to be tuned. |
| Safety | Up at once, down slowly. After a disconnect, a failed MQTT connect or no telegram published for 60 s the level goes to 11 dBm and stays there for 10 min. Start-up, WiFi connect and OTA keep their current fixed power (11 dBm and 8.5 dBm in the portal); the policy only runs when connected and idle. |
| Connection set-up | Today the kit connects at the full 11 dBm (`setup()`: `WiFi.setTxPower(WIFI_TX_POWER)` before `WiFi.begin`), and the TLS handshake and the update check follow at that power. New: the set-up starts at a lower level and goes up only when an attempt fails. Start-up: first attempt at the level stored in NVS (`tx_last`, the last level the policy used, 8.5 dBm when unknown), the next attempts at 11 dBm. Reconnect after a loss: first attempt one step above the level in use, then 11 dBm (this is the recovery from Safety). The level of an attempt applies to the whole set-up phase (association, DHCP, DNS, NTP, first MQTT connect); a failed attempt goes up for the next one. While connecting, the heavy steps are spaced by `HeavyStepGate` (#127), so the peaks do not add up. The configuration portal stays at 8.5 dBm. |
| Switch | Setting "Adapt TX power to signal" in the web interface (default on), stored in NVS next to the WiFi settings. Off means the fixed 11 dBm as today. |
| Status | `/api/status` and the remote log: `tx_power_dbm`, `rssi_avg`; a log line per level change (without secrets). |
| Bursts | Sends that follow each other directly are spaced at least `SEND_GAP_MS` (250 ms): queued QoS 1 messages after a reconnect, the remote-log upload and the periodic update check. The heavy start-up steps are spaced by `HeavyStepGate` (#127); this issue reuses that gate for the log upload and does not add a second one. Normal telegram publishing (one message per 10 s or per second) is not changed. |

## Decisions on the open questions (2026-12-26)

1. Hysteresis and the 60 s minimum stay as proposed; the thresholds are checked in the field.
2. 5 dBm is allowed, on the condition that the kit recovers by itself: when the connection drops it returns to
   11 dBm at once (see Safety) and the policy waits 10 min before it goes down again.
3. `SEND_GAP_MS` stays 250 ms; a slower emptying of the QoS 1 queue after a long outage is accepted.
4. Order: build after #127 (same start-up code and `HeavyStepGate`).

## As built

- "Up at once" uses the smoothed RSSI without waiting; the 60 s minimum applies to going down only.
- The level of a set-up attempt applies until MQTT is connected. After a lost WiFi connection or a failed MQTT connect
  the kit then holds 11 dBm for 10 min (Safety).
- A level counts as stable, and is stored as `tx_last`, after 5 min connected without a change.
- QoS 1 messages that are resent after a reconnect are sent by the ESP-IDF MQTT client itself, which the sketch cannot
  space. Nothing is queued while disconnected, so this is at most the messages that were in flight.
- The measurement below is still open.

## Measurement

On a v3.1.1 kit on a meter: minimum of 3V3 and the current during a reconnect with a queue and during the log
upload, before and after, at -45 dBm and at -75 dBm. The result goes into this note and `hardware/docs/verification.md`.

## Tests

- Host test `tests/tx_power_policy_host_test.cpp`: moving average, each threshold, hysteresis, 60 s minimum, up at once
  and down slowly, fallback to 11 dBm after a failure and its 10 min hold, switch off, wrap-safe time.
- Host test of the set-up levels: start-up uses `tx_last` or 8.5 dBm and goes to 11 dBm on the next attempt; a reconnect starts one step above the level in use; `tx_last` is stored only after a stable connection.
- Host test for the send spacing (fake clock): 250 ms between queued sends, no delay for a single send.

## Documentation and release

README (setting, status fields), CHANGELOG. First as a beta (`docs/releasing.md`).

## Change 2026-12-28: own reconnect

When the kit reconnects because its network settings changed, the lost WiFi and MQTT connection do not raise the
power (`expectReconnect()`). Without MQTT within 60 s it counts as a failure after all. A new WiFi network is still
tried at full power.
