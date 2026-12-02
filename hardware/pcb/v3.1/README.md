# KiCad board file v3.1

`smartmeter-v3.1.kicad_pcb` (KiCad 7, 2 layers, 66,3 x 47,2 mm, same outline, holes, RJ12 and LOLIN positions as v3).
Generated from the v3 reference board by `../../scripts/build_v3_1.py`; Gerbers and drill files in `../../gerbers/v3.1`.
Renders: `../../notes/v3.1/pcb-v3.1-top.png` and `pcb-v3.1-bottom.png`.

Changes with respect to v3 (see `../../notes/v3.1/README.md` for the reasoning):
- New U3 (MCP1825S-3302E/AB, TO-220, pin 1 VIN, 2 GND/tab, 3 VOUT) at (137,0; 73,5): VIN on net B (Q1 collector, C1+),
  VOUT on net 3V3 (U1 pin 16 = LOLIN 3V3 pin, U2, R3, D4). New C2 1 uF on the output of U3.
- The LOLIN 5V/VBUS pin (U1 pin 1) is a separate net VBUS and goes only to the anode of D2. The Data Request pins (J1/J2 pin 2) are a new
  net REQ, fed from VBUS through D2 and from A through the new D4, so USB no longer charges C1 through the limiter (USB-only start
  current is bounded by the 3V3 regulator of the LOLIN). C1 is no longer connected to VBUS. D1, D2 and D4 are all 1N5817 (lying, DO-41).
- C1 lies in the right half of the board (pads (150,45; 31,4) and (157,95; 31,4), can along +y). The BOM part is 6800 uF 10 V
  (16 x 25 mm), but the footprint and courtyard reserve room for 10 000 uF up to 18 x 35,5 mm (to y 69,4).
- The external RGB led (D4, R4-R6) is dropped: the WS2812B on the LOLIN (IO7, mirrored by the firmware) shows the status.
- All resistors and diodes (D1-D4, R1-R3) lie flat. Nothing sits under the LOLIN module any more. D4 is at the top next to H1, D1/R1/Q1/Q2 are in the
  top-middle, D2, R2, R3, D3 and U2 in a column left of the can, U3 bottom-middle and C2 bottom-right.
- All routing redone (grid router, 0,6-0,8 mm power tracks, GND pours kept). MNEXT logo moved to the top-left corner, title text
  moved to the top strip (front and back). 

Check status: python `pcbnew.WriteDRCReport` (KiCad 7 has no DRC in kicad-cli) gives no clearance, short or unconnected
errors; the only error is the courtyard overlap of U1 with mounting hole H3, which is also in v3.
Not yet done: review by the author, 3D check against the new enclosure, prototype measurements (see notes).
