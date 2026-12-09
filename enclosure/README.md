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

## Open questions for the new design

- Printing method and material (FDM/PETG?), wall thickness, snap-fit or screws, wall or DIN-rail mounting.
- Light pipe or window for the LED on the LOLIN, label area for the EMON ID, ventilation (no significant heat).
- Cable strain relief for the RJ12 cables and the USB-C cable.

Design files (CAD source, STL/3MF, fit-check script) go in this directory, not in `hardware/`.
