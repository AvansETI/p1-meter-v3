# Dashboard: one power line and one signed bar chart (#54)

Status: proposed. Builds on #9 (web interface), design `2026-12-02-web-interface.md`.

Update 2026-12-11: the energy bars are per hour and both charts cover the last 24 hours. This replaces the rows
"Data", "Energy per quarter" and the "Out of scope" entry on longer history below; see "24-hour window".

## 24-hour window

| Topic | Decision |
|---|---|
| Time axis | Fixed window of 24 h ending at the kit time, identical in both charts, labels at whole local hours. Points and bars are placed by timestamp; the oldest, partly visible hour is clipped. |
| Energy | One pair of bars per hour (24 finished hours plus the running one). `/data`: `hours.{start,delivery,return_delivery}`. |
| Power | Average net power over all telegrams per `WEB_PW_STEP_S` (120 s, 720 values), `int16_t` in 10 W units (1.4 KB RAM). `/data`: `power.{start,step,net}`. |
| Memory | `WEB_PW_STEP_S` in `WebLogic.h` is the only setting: 300 or 600 reduces RAM and the size of `/data`. |
| Limits | RAM only, empty after a restart; nothing is recorded while the clock is not synchronised. |

## Problem

The Dashboard tab draws three canvases: power with two series (delivery, return delivery), and two bar charts per
quarter (delivery only, return delivery only). A household normally delivers *or* returns, so two series and two bar
charts cost space and hide the net situation.

## Decisions

| Topic | Decision |
|---|---|
| Data | Unchanged. `/data` keeps `power_consumption`, `power_production`, `sample_unix`, `quarters.{start,delivery,return_delivery}`. The signed series are computed in `prep()` in the browser. |
| Net power | `net[i] = power_consumption[i] - power_production[i]` (kW). Positive = delivery (from the grid), negative = return delivery (to the grid). If either value is `null` the point is `null` (a gap, as now). |
| Energy per quarter | **Two bars per quarter**, on the same x position: delivery as a bar **up** from the zero line (`+delivery`), return delivery as a bar **down** (`-return_delivery`). They never overlap because they grow in opposite directions, so a quarter with both shows both. Nothing is netted. A `null` gives no bar for that side. |
| Charts | Two canvases instead of three: "Power (kW)" and "Energy per quarter (kWh)". |
| Zero line | Always inside the value range: `lo = min(lo, 0)`, `hi = max(hi, 0)`. Drawn as a solid line in the foreground colour, heavier than the grid lines, with its own "0" label. The value range is `-max(return)` to `+max(delivery)`; grid lines: top, zero, bottom (the zero line is a grid line). |
| Sides not by colour alone | Delivery uses `--c1`, return delivery `--c2` (as the legend does today). Position (above/below zero), a sign on the axis labels (`+0.45`, `-0.30`, `0`) and the caption all carry the meaning, so colour is never the only cue. Bars: delivery `--c1` up, return delivery `--c2` down. The power line is one line, split in colour at the zero crossing: each segment between two points is drawn in the colour of the point it ends at; a crossing segment is cut at y = 0 by linear interpolation. |
| Explanation | One caption under each chart (existing `.cap` element): `+ delivery (from the grid)` with the `--c1` swatch and `- return delivery (to the grid)` with the `--c2` swatch, plus the latest value with sign and unit (power: the net value; energy: the latest quarter's delivery and return delivery separately). |
| Empty states | Unchanged texts: "No data yet" (power, fewer than 2 samples) and "No complete quarter yet". |
| Layout | Same canvas height (150 px), same left padding for the axis labels (46 px, wide enough for `-0.30`). Phone layout unchanged. There are no tooltips today, so none are added. |
| Range with one sign only | Delivery only: the zero line is the bottom of the chart and bars stand on it, as now. Return only: bars hang from the top. No wasted space for the empty side. |
| Out of scope | New data, longer history, download/export, any chart library or external resource. |

## Implementation (WebUi.h only)

- `CH` gets two entries: the power chart has one net series with two colours (positive, negative); the energy chart has
  two bar series (`q_delivery` up in `--c1`, `q_ret_neg` down in `--c2`). `buildCharts()` makes the two caption items per chart.
- `prep()` adds `d.p_net` (net power) and `d.q_ret_neg` (return delivery negated, so both bar series are drawn from zero with the same code).
- `draw()` is generalised: value range always includes 0, `y0` from the range, bars and line segments coloured by sign.
  The separate `lo=c.bars?0:Infinity` branch goes away (both chart types use the zero-inclusive range).
- Dropping one canvas and one series, so the page should shrink slightly; the zero-crossing code adds a few
  lines. The PR states the measured numbers.

## Budget

The app partition was at 74 % (web interface design). Expected change: roughly 0 to +0.3 KB of PROGMEM and no extra
RAM (one canvas fewer, two derived arrays of at most the existing length). The PR lists the binary size and free heap
before and after, taken from the build output and `/api/status` on a device.

## Tests

- `tests/`: check whether the page logic is testable there; if not, the acceptance check is manual on a device with
  (a) delivery only, (b) return only, (c) a sign change, (d) a quarter with both (two bars), (e) no data / no complete quarter,
  on a phone-width viewport.

## Decision log

- Quarter with both delivery and return: two bars (up and down), decided by the owner; netting was considered and rejected.
