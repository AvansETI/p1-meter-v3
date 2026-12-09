# 20 s averages in the published telegram (#100)

Status: decisions taken, waiting for approval of the design. Nothing is built yet.

## Goal
Publish, every 20 s, a telegram in which the instantaneous values are the mean over the window and the counters are
the last known readings. The CRC is recalculated.

## Verdict
Feasible. Needs about 1 KB of RAM and an integer-only parser of OBIS lines; no hardware or protocol change.
The real costs are in what the data means afterwards (see Implications), not in the code.

## Current behaviour
- `mqtt_heartbeat()` publishes the latest `p1_buf` at most once per `MQTT_TOPIC_UPDATE_RATE_MS` (20 s). Telegrams in
  between are received (DSMR 5: 1 per s, DSMR 4: 1 per 10 s) and dropped. The published value is therefore one
  sample out of ~20.
- `p1_time` is the receipt time of the last telegram; the parser uses it as the point time (`timestamp`).

## Design
New `P1Average.h` (no Arduino dependency, host-testable), in one pipeline with #99 and a shared `P1Crc.h`:

`push(telegram)` for every received telegram, `build(out, outSize)` at publish time, then `reset()`.

1. **Per telegram**: check the CRC of the sample (when it has one). A wrong CRC is only counted; the sample is
   still used for the averages and the "last known" values (owner decision 2026-12-09). Keep the text of the
   last telegram.
2. **Classification by OBIS code, whitelist for averaging**:
   - Averaged: `1-0:1.7.0`, `1-0:2.7.0`, `1-0:21.7.0` / `22.7.0` / `41.7.0` / `42.7.0` / `61.7.0` / `62.7.0`
     (power per phase), `1-0:32.7.0` / `52.7.0` / `72.7.0` (voltage), `1-0:31.7.0` / `51.7.0` / `71.7.0` (current),
     `1-0:3.7.0` / `4.7.0` (reactive power).
   - Everything else is last known: meter readings `x.8.x`, `0-n:24.2.1` (gas, water, heat: the value is a reading
     with its own timestamp), `0-n:24.3.0` and its value line (DSMR 2.2), `96.7.x`, `32.32.0` and the other sag/swell
     counters, `99.97.0`, tariff `96.14.0`, meter clock `0-0:1.0.0`, `1-3:0.2.8`, device types, limiter/breaker.
   - An unknown OBIS code is copied from the last telegram, never averaged.
3. **Arithmetic**: values are parsed to integers in the unit of their last digit (`01.865*kW` = 1865) and summed in
   `int64`; the mean is rounded half up and written back with the width and decimals of the line in the last
   telegram. No floats, so output is deterministic and host-testable. Per value one `int64` sum and a count: with
   ~20 averaged codes this is about 400 bytes.
4. **A line that is absent in some samples** (e.g. a phase) is averaged over the samples that have it; its
   position comes from the last telegram.
5. **Window**: all valid samples since the previous publish attempt, success or not. After a disconnect there is no
   stale window of minutes: the window is reset on every attempt.
6. **Window of one sample** (a kit that sends every 20 s or slower, or one valid sample): the published telegram
   is that sample, with the CRC recalculated (which is the same value when the sample was valid).
7. **No sample in the window**: publish the last telegram unchanged (as today) rather than nothing, so the
   app's "live" check does not drop.
8. **CRC**: CRC-16/ARC over `/` up to and including `!`, as in the parser. Always recalculated, because the text is
   no longer the one the meter signed.
9. **Timestamp**: `datagram.timestamp` stays the receipt time of the last telegram in the window. Meter clock
   `0-0:1.0.0` also comes from that telegram, so the parser's `clock_offset_s` keeps its meaning.
10. **Local copy** (web interface, `webParseMeterIdent`, `webParseP1Totals`, TCP server) keeps the raw `p1_buf`.

## Implications
- **Peaks flatten.** A 4 s kettle or heat-pump spike at 2 kW shows as ~0.4 kW in a 20 s mean. That is the intended
  smoothing and it makes energy estimates from power better (the mean is the integral over the window, a sample is
  not), but a maximum power per day derived from the published values will be lower than from single samples. The
  app has no peak-power feature (checked: only the live chart and summary maxima), but the live chart gets
  smoother.
- **Information is lost for good.** The raw samples are not stored anywhere. A later wish for 1 s data cannot be
  met from this data. There is deliberately no setting to switch it off (owner decision).
- **Counters stay exact**, so quarter-hour and cost calculations in the app, which are based on meter readings,
  are not affected.
- **Series break.** Existing history holds samples, new history holds 20 s means. Slightly different statistics
  (lower variance), no change of units or field names.
- **Diagnostics change.** The published CRC is always fresh, so the parser's `crc_valid=false` (7.7 % of old
  telegrams) no longer shows up. This supersedes the rule in the #99 design that an already wrong CRC is left
  alone. The signal is kept on the status page as "CRC errors: n/total" (wrong-CRC telegrams / telegrams since
  start). The line is hidden when the meter sends no CRC (DSMR 2.2/3); the Telegrams line stays as it is.
  Wrong-CRC telegrams still count in the means, so a corrupted value can slip into a mean.
- **DSMR 4 kits** (10 s interval) average two samples; **kits that send every 20 s or more** average nothing.
- **Parser compatibility**: it recognises lines by OBIS code with the regex `(\d+)-(\d+):(\d+\.\d+\.\d+)(\(...\))*`
  and ignores unknown JSON keys. Because width, decimals and unit of every line stay as in the source, no parser
  change is needed. Verify with a replay test.
- **Payload size** is unchanged. CPU: parsing ~40 lines per telegram at most once per second is negligible on the
  ESP32-C3.
- **Alternative of marking the data**: an extra attribute (`"avg_n"`) in the JSON would let the parser tell means
  from samples. Not needed for the app; skipped unless the parser owner wants it.

## Risks
- Misclassifying a counter as an instantaneous value would corrupt the data. Mitigated by the whitelist and by a
  host test that runs all real telegram samples in `testdata.h` and checks that every non-whitelisted line is
  byte-identical.
- Meter-specific variants (BE e-MUCS demand `1-0:1.4.0`, Luxembourg reactive values): already last known unless
  whitelisted; revisit per meter after the beta.
- Rounding: half up on the last digit; tests compare against a reference computation.

## Decisions (owner, 2026-12-08)
1. **No switch** in the web interface: averaging is always on. The raw sample is only kept in the local copy.
2. **Wrong-CRC samples are counted** and shown on the status page as "CRC errors: n/total" (diagnostics replace the parser's `crc_valid`). They are **not** excluded from the means (changed 2026-12-09).
3. **No sample in a window**: publish the last telegram unchanged, as today.
4. Pipeline order shared with #99: average, then remove IDs, then one CRC pass. #99 is built first.

## Out of scope
Another interval or a configurable window; changes in the parser or the app.

## Tests
`tests/p1_average_host_test.cpp`: means and rounding, formatting of width/decimals/unit, counters from the last
sample, whitelist (unknown code unchanged), phase missing in some samples, window of 1, wrong-CRC sample
counted and used, empty window -> last telegram unchanged, DSMR 2.2 gas two-line value, CRC valid over the output, `millis()`
wrap. A replay of the output through the parser's own tests (outside this repo).

## Release
Changelog entry; numbered beta first.
