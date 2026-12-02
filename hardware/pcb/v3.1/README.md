# KiCad board file v3.1

`smartmeter-v3.1.kicad_pcb` (KiCad 7, 2 layers, 66,3 x 47,2 mm, same outline, holes, RJ12 and LOLIN positions as v3).
Generated from the v3 reference board by `../../scripts/build_v3_1.py`; Gerbers and drill files in `../../gerbers/v3.1`.
Renders: `../../notes/v3.1/pcb-v3.1-top.png` and `pcb-v3.1-bottom.png`.

Changes with respect to v3 (see `../../notes/v3.1/README.md` for the reasoning):
- New U3 (MCP1825S-3302E/AB, TO-220, pin 1 VIN, 2 GND/tab, 3 VOUT) at (137,0; 73,5): VIN on net B (Q1 collector, C1+),
  VOUT on net 3V3 (U1 pin 16 = LOLIN 3V3 pin, U2, R3, D4). New C2 1 uF on the output of U3.
- The LOLIN 5V/VBUS pin (U1 pin 1) is a separate net VBUS and goes only to the anode of D2 (D2 cathode stays on A).
  C1 is no longer connected to VBUS.
- All routing redone (grid router, 0,6-0,8 mm power tracks, GND pours kept). MNEXT logo moved 1,5 mm right, title text
  moved to the top strip (front and back).

Check status: python `pcbnew.WriteDRCReport` (KiCad 7 has no DRC in kicad-cli) gives no clearance, short or unconnected
errors; the only error is the courtyard overlap of U1 with mounting hole H3, which is also in v3.
Not yet done: review by the author, 3D check against the new enclosure, prototype measurements (see notes).
