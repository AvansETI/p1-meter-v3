# TLS retries and spread start-up load (#127)

Status: draft, waiting for approval (2026-12-15). Related: #76 (MQTT over TLS), #12 (failover), #80 (start-up fix),
#126 (log truncation), `hardware/docs/verification.md`.

## Problem

1. After one failed TLS attempt the kit falls back to plain MQTT as soon as it has been without a connection for
   `MQTT_FAIL_AFTER_MS` (45 s), before the MQTT client tries again (`MQTT_RETRY_TIMEOUT`, 60 s). A transient error,
   for example the first handshake after the clock was set, is enough. #76 does not define a number of attempts or a wait.
2. A v3.1.1 kit powered from a P1 port sometimes restarts (reset reason 1). The reset supervisor U2 on EN gives that
   reason as well, so it does not prove that the supply vanished. The start-up in `setup()` runs the heavy steps
   directly after each other: WiFi connected, DNS, NTP, update check (HTTPS, TLS), then `mqtt_init()` (TLS handshake).
   In a start-up log the update check ended at 8008 ms and the MQTT handshake started right after it.

The hardware simulation (`hardware/sim/verify_v31.py`) passes with 10 000 uF in the worst corner without power save,
but its load profile has no TLS handshake. Power save stays off: with it on the MQTT connection dropped and DNS/NTP
answers came late (comment at `WiFi.setSleep(false)`).

## Decisions

| Topic | Decision |
|---|---|
| Attempts | `MQTT_TLS_ATTEMPTS 3` and `MQTT_TLS_ATTEMPT_GAP_MS 5000` in `MqttTls.h`. A failed attempt is a handshake failure or a TCP error on the TLS port (`onTlsTransportFailure`). A refused login and certificate warnings do not count (as in #76). |
| Counting | `MqttTlsPolicy` gets `attempt` (1..3) and `nextAttemptAt`. A failed attempt with `attempt < 3` returns `MQTTT_RECONNECT` in the same mode when `nextAttemptAt` is reached (5 s after the failure). The third failed attempt takes the existing fallback path (`MQTTT_PLAIN_FALLBACK`) at once, without waiting for `MQTT_FAIL_AFTER_MS`. A successful connection resets `attempt`. |
| Per round | The counter starts again at 1 for every connection round: a new start, and each TLS probe after the fallback (`probeStartedAt`). A probe that fails after its third attempt returns to the fallback mode as it does now. |
| Failover (#12) | Unchanged: `MqttFailover` still switches to the secondary after `MQTT_FAIL_AFTER_MS` without a connection. The attempts must finish before that: 3 attempts and 2 gaps take about 10 s plus the time of the attempts. If a TCP connect timeout is long (to be checked, ESP-IDF default), the attempts can take longer than 45 s on an unreachable host; then the failover timer wins and the next server is used first. Documented, not changed. |
| Log | Per failed attempt `MQTT <role> <host>: TLS attempt n/3 failed (<reason>)`; the fallback message names the number of failed attempts. All messages fit the limit (#126, test with the longest host name). |
| Status | `/api/status` per server: `tls_attempt` (0 when not retrying). |
| Heavy-step gate | New pure logic `HeavyStepGate` (`HeavyStepGate.h`, no Arduino dependency). Constants `HEAVY_STEP_DELAY_MS 1000` (after the IP address) and `HEAVY_STEP_GAP_MS 1000` (between two heavy steps). `allow(now)` is true when both have passed; `done(now)` records the end of a step. Heavy steps are the update check at start-up, the first MQTT connection and each later TLS client creation (`mqtt_init()` in TLS mode), and the periodic update check. |
| Start-up | In `setup()` the gate waits (`delay` in steps of 100 ms, the web server starts later anyway) before `otaBootCheck()` and again before `mqtt_init()`. After a WiFi reconnect the gate is reset with the new IP time, and `mqtt_heartbeat()` creates the client only when `allow()` is true. |
| One at a time | The periodic update check does not start while the MQTT TLS client is connecting, and an MQTT (re)connect does not start during an update download (gate state `busy`). |
| Not changed | Power save, TX power (11 dBm), 802.11b off, supervisor, hardware. Lowering the TX power further is a follow-up if the measurement shows it is needed. |

## Measurement (before and after)

The load of the TLS handshake is not in the simulation, so the effect is measured, not assumed. On a v3.1.1 kit on a
meter (scope on C1 = point B and on 3V3, trigger on the reset):

1. Current firmware: record the minimum of B and 3V3 during WiFi connect, update check and MQTT handshake.
2. With the gate: the same, and the number of resets over 20 power cycles.

The numbers and the minimum voltages go into this note and into `hardware/docs/verification.md` ("Open" list).
If the minimum of 3V3 stays below the trip level of U2 (2.85-3.0 V) with a gap of 1 s, the gap is raised (constant) or
the TX power is lowered during start-up.

## Tests

- Host test `tests/mqtt_tls_host_test.cpp`: three attempts 5 s apart with a fake clock, then fallback; success on
  attempt 2 and 3 (no fallback, counter reset); certificate warning and refused login do not count; fallback switched
  off; the counter starts again at every probe; wrap-safe `millis()`.
- Host test `tests/heavy_step_gate_host_test.cpp`: nothing before 1 s after the IP address, 1 s gap between two steps,
  reset after a reconnect, `busy` blocks, wrap-safe time.
- Existing failover tests (`tests/mqtt_failover_host_test.cpp`) stay unchanged and green.

## Documentation and release

README (TLS attempts, start-up order), `/api/status` description, CHANGELOG. First as a beta (`docs/releasing.md`).

## Open questions

1. Is 1 s enough? To be set by the measurement above.
2. ESP-IDF TCP connect timeout of the MQTT client on an unreachable host: to be checked, it decides whether the
   attempts fit within `MQTT_FAIL_AFTER_MS`.
3. Should the periodic update check also wait for a quiet MQTT connection (this note says: yes, `busy`)?
