# KiCad board v3.1.1

`smartmeter-v3.1.1.kicad_pcb` (KiCad 7, 2 layers, 1.6 mm, 66.3 x 47.2 mm). Gerbers: [`../gerbers`](../gerbers). Renders:
[`../docs/pcb-top.png`](../docs/pcb-top.png), [`../docs/pcb-bottom.png`](../docs/pcb-bottom.png). The design is described in
[`../docs/design-notes.md`](../docs/design-notes.md).

- Outline, mounting holes (3 x M3), RJ12 sockets and the LOLIN position are those of the SmartMeter rev 2.1 / v3.0 board.
- The board was generated from the v3.0 board with a script and routed with a simple grid router; it is edited in KiCad from now
  on. (v3.0 and the script are in the git history, see [`../README.md`](../README.md).)
- KiCad 7 has no DRC in `kicad-cli`; the check used here is `pcbnew.WriteDRCReport`. Result: no clearance, short or unconnected
  errors; the one remaining error (courtyard of the LOLIN against mounting hole H3) is intended.
- Export Gerbers: `kicad-cli pcb export gerbers --layers F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts` and
  `kicad-cli pcb export drill --format excellon --excellon-separate-th`.

Back silkscreen: MNEXT logo, "P1-Smartmeter v3.1.1" and "Lectoraat Smart Energy" (readable when the board is turned over). Front: MNEXT logo and "SmartMeter v3.1.1 ESP32-C3".
