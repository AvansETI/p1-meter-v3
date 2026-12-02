# Enclosure

Complete redesign of the enclosure for the P1 meter kit (v3 / v3.1). The previous enclosure (v4.2 STL, v4.6 previews)
is not good enough and is kept only as a reference in [`legacy/`](legacy/); nothing from it has to be reused.

Hardware and firmware live in [`../hardware`](../hardware) and [`../firmware`](../firmware).

## Inputs from the hardware (v3 board, `../hardware/pcb/smartmeter-v3.kicad_pcb`)

- Board 66.3 x 47.2 mm, 1.6 mm, 2 layers. Three M3 mounting holes (3.2 mm) at (129.8, 33.0), (160.1, 72.9), (101.2, 73.0)
  in KiCad coordinates (outline X 97.54-163.83, Y 29.46-76.71). The outline, the holes and the RJ12 positions come from
  the older SmartMeter rev 2.1 and should stay the same if possible.
- Two RJ12 jacks (J1 meter, J2 pass-through) on one long edge, a LOLIN C3 Mini on female headers (USB-C at one short edge,
  about 13.5 mm above the board), a status LED (RGB, 5 mm) that must be visible, and the buffer capacitor C1.
- Height drivers: C1 is currently 41 mm tall standing (hardware v3.1 may lay it down or use 6800 uF, see
  `../hardware/notes/v3.1/README.md`), the TO-220 LDO (v3.1) is about 16 mm tall.
- The kit can be powered from the meter (RJ12 pin 1) or from USB; both must stay reachable.

## Open questions for the new design

- Printing method and material (FDM/PETG?), wall thickness, snap-fit or screws, wall or DIN-rail mounting.
- Light pipe or window for the RGB LED, label area for the EMON ID, ventilation (no significant heat).
- Cable strain relief for the RJ12 cables and the USB-C cable.

Design files (CAD source, STL/3MF, fit-check script) go in this directory, not in `hardware/`.
