# Enclosure

Complete redesign of the enclosure for the P1 meter kit (v3.1.1). The previous enclosures (v4.2 and v4.6, for the older kits)
were removed; they are in the git history if needed (`main` at commit `3e2d0ad`).

Hardware and firmware live in [`../hardware`](../hardware) and [`../firmware`](../firmware).

## Inputs from the hardware (v3.1.1 board, `../hardware/pcb/smartmeter-v3.1.1.kicad_pcb`)

- Board 66.3 x 47.2 mm, 1.6 mm, 2 layers. Three M3 mounting holes (3.2 mm) at (129.8, 33.0), (160.1, 72.9), (101.2, 73.0)
  in KiCad coordinates (outline X 97.54-163.83, Y 29.46-76.71). The outline, the holes and the RJ12 positions come from
  the older SmartMeter rev 2.1 and should stay the same if possible.
- Two RJ12 jacks (J1 meter, J2 pass-through) on one long edge, a LOLIN C3 Mini on female headers (USB-C at one short edge,
  about 13.5 mm above the board) whose WS2812B status LED must be visible (window or light pipe), and the buffer capacitor C1.
- Height drivers: C1 lies flat (BOM 6800 uF 16 x 25 mm; the board has room for 18 x 35.5 mm), so about 18 mm; the TO-220 LDO is about 16 mm tall.
- The kit can be powered from the meter (RJ12 pin 1) or from USB; both must stay reachable.

## Design (first version)

Two printed parts, FDM, PETG or PLA, 0.2 mm layers, no supports (print the base floor-down and the lid top-down).

- **Base**: floor 2.4 mm, three standoffs (4 mm, for the solder tails) with a 3 mm locating pin through each M3 hole. No screws:
  the lid holds the board down with two pillars (H1, H2, with a socket over the pin). H3 sits under the LOLIN, so there the
  pin only locates the board sideways.
- **Lid**: snaps over a rebate on the base (4 bumps, skirt windows); seam is flush on the outside. Inner height about 29.5 mm for C1.
- **Openings**: one window for both RJ12 jacks (top edge), a rounded slot for USB-C (left end), a through hole with a 1.2 mm
  walled light baffle (square tube) down to 0.5 mm above the LED (3 x 3 mm, measured), a 0.4 mm label recess for the EMON ID on the lid. The lid top has the MNEXT logo (taken from the PCB), "P1-Smartmeter" and
  "Lectoraat Smart Energy" engraved 0.6 mm (fill with a contrasting colour or pause the print for a colour change).
- Overall about 72 x 53 x 41 mm.

Files: `enclosure.py` (parametric source, [build123d](https://github.com/gumyr/build123d)), `fit_check.py` (interference check
against part envelopes from the KiCad board and the USB-C plug), `board.json` (from `tools/extract_board.py`, needs KiCad's
`pcbnew`), `out/*.stl|step`.

```
python -m venv .venv && .venv/bin/pip install -r requirements.txt
.venv/bin/python enclosure.py && .venv/bin/python fit_check.py
```

## Measured (on a populated board)

LOLIN underside 11 mm and module top 16 mm above the board, no overhang at the USB-C end, USB-C centre 14 mm, plug overmould
13 x 5 mm, LED 3 x 3 mm (5 mm from the USB end and 5 mm from a long edge, top 16 mm), C1 top 20 mm, IO9 button reachable
with a paperclip: 2.2 mm hole 4.2 mm from the short side and 13 mm above the board. Material PLA; the kit is stuck down with
double-sided tape on the flat back of the base.

## To verify

- Confirmed by the owner: `LED_EDGE = "bottom"` (away from the RJ12 jacks) and the IO9 hole in the long wall away from the jacks.
- Heights of U3, Q1, Q2, U2, C2 are still estimates (jacks measured: 12 mm) (`HEIGHT` in `tools/extract_board.py`).
- Snap-fit clearances (`GAP` 0.075 mm, bump size) are confirmed by a test print of the current dimensions. PLA is brittle for snaps; PETG is the safer choice.

## Open questions

- Cable strain relief for the RJ12 and USB-C cables.
