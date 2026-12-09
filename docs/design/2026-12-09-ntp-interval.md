# Longer NTP interval for stable clocks (#104)

Status: proposed. Extends `2026-12-02-ntp-time-sync.md` (#13).

## Problem

The interval is `clamp(2 s / max(|drift_ppm|, 5 ppm), 300 s, 3600 s)`. A kit with typical C3 drift (tens of ppm)
always sits on the 1 h cap, although its offset would stay well below the 5 s requirement for much longer.

## Decision

Keep the proportional drift model and change the constants. A double/halve scheme was considered and rejected:
an offset of 100 ms says little without the interval it built up over, and the proportional interval already
converges in one step without oscillation.

| Constant | Old | New |
|---|---|---|
| `TIMESYNC_TARGET_S` (offset that may build up between two syncs) | 2.0 | 1.0 |
| `TIMESYNC_INTERVAL_MAX_S` | 3600 | 21600 (6 h) |
| `TIMESYNC_MAX_AGE_S` | 6 h | 8 h |
| `TIMESYNC_INTERVAL_MIN_S`, `TIMESYNC_MIN_DRIFT_PPM`, backoff | unchanged | unchanged |

- `interval = clamp(1 s / max(|drift_ppm|, 5 ppm), 300 s, 21600 s)`. Drift <= 46 ppm gives the cap, 100 ppm gives
  10 000 s, 400 ppm 2500 s, the 300 s floor from ~3300 ppm.
- Jitter stays +-10 %, but the jittered value is clamped to the maximum, so no interval exceeds 6 h.
- `timeSyncMaxAgeSeconds` is `min(8 h, 4 s / max(drift, 50 ppm))`. The maximum age must stay above the longest
  interval plus the 5 s time-out, otherwise the kit would report "not synchronised" just before every sync.
  At 8 h and 50 ppm the offset is at most 1.4 s, well inside the 4 s bound.
- With the 1 s target the offset before a sync is at most about 1 s for every drift above 46 ppm, so the 5 s
  requirement keeps a margin of 4 s. Below 46 ppm it is smaller still.
- Until the drift is known (first sync after boot) the interval is a fixed 900 s (+-10 %), so the first drift
  estimate (needs >= 300 s between syncs) follows after ~15 minutes instead of after 6 h. Without this the longest
  interval would apply from the first sync on, with a drift nobody has measured yet.
- The confirming sync (`|offset| > 2 s`), backoff and failure handling are unchanged.

## Risks

- Temperature changes can shift the drift within hours. The estimate (EMA 0.5) follows at the next sync; the
  1 s target and the 4 s bound in the max age absorb one 6 h interval with up to ~3x the measured drift.
- A kit that reboots restarts at the first-sync interval; the drift is not persisted (out of scope).

## Tests

- Host test `tests/time_sync_host_test.cpp`: clamp at 300 s and 21 600 s, target 1 s (e.g. 20 ppm -> cap,
  100 ppm -> 10 000 s, 400 ppm -> 2500 s, 5000 ppm -> floor), jittered value never above the
  maximum, max age 8 h cap and the 4 s / 50 ppm limit.
- Simulated-drift build (`-DTIMESYNC_SIMULATED_DRIFT_PPM=n`): interval shortens with n, offset before each sync < 5 s.

## Build order

1. Constants and jitter clamp in `TimeSync.h`, host test.
2. Update design #13 and README values.
3. Beta release (numbered beta first).
