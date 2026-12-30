# Dashboard: tooltips on the charts, green for return delivery (#189)

Status: built 2026-12-30, not yet tested on a kit. Builds on #54 (`2026-12-04-signed-dashboard-charts.md`) and replaces its "no tooltips" note.

## Decisions

| Topic | Decision |
|---|---|
| Colour | `--c2` (return delivery) becomes green: `#067647` in the light theme, `#5fd39a` in the dark theme. Line, bars and legend all use `--c2` already. The unused `--c3` and `--c4` are removed. Delivery stays blue. |
| Input | Pointer events on each canvas: mouse hover, or touch and slide. `touch-action: pan-y` keeps vertical page scrolling; a horizontal slide moves the tooltip. |
| Selection | The time slot under the pointer: a 120 s power point or one hour of energy. An empty slot is selected too and reads "no data", not 0. |
| Marker | Power: a vertical line and a dot on the point. Energy: a light band behind the selected hour. |
| Tooltip | An HTML box at the top of the chart, beside the marker, clamped to the chart width. Filled with `textContent`. |
| Power text | `14:32` and `+0.45 kW delivery` or `-0.30 kW return delivery`. |
| Energy text | `14:00-15:00` (running hour: `14:00-now`), `+0.450 kWh delivery`, `-0.120 kWh return delivery`. |
| Closing | Mouse: when the pointer leaves the chart. Touch: stays after lifting the finger (the finger hides the chart); closes on a tap outside the chart, or when the touch turns into a page scroll. |
| Refresh | The selection is kept as a time, not an index, so it survives the 10 s refresh. It closes when it slides out of the 24-hour window. |
| One at a time | Selecting in one chart closes the tooltip of the other. |

## Implementation (`WebUi.h`)

- Each canvas gets a positioned wrapper with the tooltip box.
- `pick(chart, data, time)` returns the slot (start, end, values) without touching the DOM, so it can be tested.
- `draw()` draws the marker when the chart has a selection; pointer events only redraw that chart.
- `WebUiGz.h` is regenerated.

## Also

- Installation manual (`hardware/docs/src/build_manual.py`): "orange" becomes "green", one sentence on the
  tooltip, both languages, PDFs rebuilt.

## Budget

No libraries. The gzipped page is 16874 bytes now; expected increase about 0.6 KB of flash and no extra RAM on
the kit. Measured: 17934 bytes (+1060).

## Tests

- New `tests/chart_tooltip_test.js` (extracts `pick()` and the text formatting from `WebUi.h`, added to CI):
  slot selection, window edges, empty slots, running hour, signs.
- On a kit, or a local page with sample data: mouse and phone, light and dark, both ends of the chart,
  vertical scrolling over a chart, a refresh with an open tooltip.
