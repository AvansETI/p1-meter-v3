# KiCad board file v3.1

`smartmeter-v3.1.kicad_pcb` (KiCad 7, 2 layers, 66,3 x 47,2 mm, same outline, holes, RJ12 and LOLIN positions as v3).
Generated from the v3 reference board by `../../scripts/build_v3_1.py`; Gerbers and drill files in `../../gerbers/v3.1`.
Renders: `../../notes/v3.1/pcb-v3.1-top.png` and `pcb-v3.1-bottom.png`.

Changes with respect to v3 (see `../../notes/v3.1/README.md` for the reasoning):
- New U3 (MCP1825S-3302E/AB, TO-220, pin 1 VIN, 2 GND/tab, 3 VOUT) at (137,0; 73,5): VIN on net B (Q1 collector, C1+),
  VOUT on net 3V3 (U1 pin 16 = LOLIN 3V3 pin, U2, R3, D4). New C2 1 uF on the output of U3.
- The LOLIN 5V/VBUS pin (U1 pin 1) is a separate net VBUS and goes only to the anode of D2 (D2 cathode stays on A).
  C1 is no longer connected to VBUS.
- C1 is now a lying 6800 uF 10 V can (16 x 25 mm, pitch 7,5 mm, e.g. Panasonic EEU-FK1A682) in the top-right corner, pads
  at (151,25; 31,4) and (158,75; 31,4), can along +y (to y 58,9). The external RGB led (D4, R4-R6) is dropped: the WS2812B on the LOLIN (IO7, already mirrored by the firmware) shows the status; IO3/IO1/IO0 are free.
- R3, D3 and U2 sit under the LOLIN module (about 8 mm free, flat underside), at least 6 mm from the header rows.
- All routing redone (grid router, 0,6-0,8 mm power tracks, GND pours kept). MNEXT logo moved to the top-left corner, title text
  moved to the top strip (front and back). U3 at (137,0; 73,5), C2 at (146; 75).

Check status: python `pcbnew.WriteDRCReport` (KiCad 7 has no DRC in kicad-cli) gives no clearance, short or unconnected
errors; the only error is the courtyard overlap of U1 with mounting hole H3, which is also in v3.
Not yet done: review by the author, 3D check against the new enclosure, prototype measurements (see notes).
