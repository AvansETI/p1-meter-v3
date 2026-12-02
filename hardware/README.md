# SmartMeter v3 hardware (ESP32-C3) — work in progress

This directory holds the **hardware** only; the firmware lives in [`../firmware`](../firmware).
`notes/v3.1/` contains the v3.1 redesign work (concept schematic, draft BOM, simulations).

Recovered on 2026-11-24 from the design session of 2026-11-10; the original working
directory was lost. Kept on a local branch only.

- `docs/ontwerp.html` — design document (concept 4): schematic, calculations, simulations
- `docs/bestel.html` — parts list, PCB ordering and assembly order
- `docs/handleiding.html` — assembly guide (part C)
- `docs/SmartMeter-v3-ontwerp-onderdelen-bestukking.pdf` — design, parts list and assembly guide in one PDF
- `bom/SmartMeter-v3-BOM.csv` — bill of materials (semicolon separated)
- `scripts/schematic.py` — schematic (schemdraw), `scripts/sim.py` — supply simulation
  (`python sim.py out`), `scripts/build.py` / `finish.py` — PCB generation (KiCad 7 pcbnew)
- `out/` — generated schematic and simulation plots
- `img/` — PCB renders (top/bottom) and enclosure v4.6 previews (screenshots only)
- The enclosure moved to [`../enclosure`](../enclosure) (old v4.2 STL and scripts in `../enclosure/legacy`);
  `img/doos-v46.png` stays here because the assembly guide uses it

Gerbers as ordered: `gerbers/v3/`; KiCad board file: `pcb/`. Not recovered: enclosure v4.6 STL/3MF and the TME order CSVs.
The Gerbers were ordered at JLCPCB; the parts at TME.
