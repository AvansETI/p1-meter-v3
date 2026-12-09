# SmartMeter v3.1.1 hardware (ESP32-C3)

Hardware of the P1 meter kit around a LOLIN C3 Mini. The firmware lives in [`../firmware`](../firmware), the enclosure in
[`../enclosure`](../enclosure). v3.0 was the first proof of concept (board ordered 2026-11-10); its files were removed from the
tree so they cannot be confused with v3.1.1 (they are in the git history, last on `main` at commit `3e2d0ad`).

**Versions:** firmware for hardware `v3.1` (`HW_REVISION "v3.1"` in the firmware and in `hardware_revisions` of the OTA manifest) runs on every hardware v3.1.x, so v3.1.1 needs no separate firmware revision.

| Path | Contents |
|---|---|
| [`pcb/`](pcb/) | KiCad 7 board `smartmeter-v3.1.1.kicad_pcb` (66.3 x 47.2 mm, 2 layers) |
| [`gerbers/`](gerbers/) | Gerber and drill files of that board |
| [`bom/bom-v3.1.1.csv`](bom/bom-v3.1.1.csv) | Bill of materials (semicolon separated) |
| [`docs/smartmeter-v3.1.1-hardware-en.pdf`](docs/smartmeter-v3.1.1-hardware-en.pdf) | Complete hardware design, parts list and assembly guide with test procedure (English) |
| [`docs/smartmeter-v3.1.1-hardware-nl.pdf`](docs/smartmeter-v3.1.1-hardware-nl.pdf) | The same document in Dutch |
| [`docs/design-notes.md`](docs/design-notes.md) | Design, decisions and rejected options |
| [`docs/verification.md`](docs/verification.md) | Netlist check, simulation and calculations before the first prototype |
| [`sim/`](sim/) | Power-path model (`sim.py`) and the verification script (`verify_v31.py`, results in `verify_v31_results.txt`) |

The PDFs and `bom/bom-v3.1.1.csv` are generated from one source: `python3 docs/src/build_docs.py` (needs a headless Chromium).

Status: ready for a prototype order, not built or measured yet.

## Circuit (nets)

The board has no separate schematic file; the netlist is the board and is checked against this table by `sim/verify_v31.py`.

| Net | Pins |
|---|---|
| P1_5V | J1.1, J2.1, D1 anode |
| A | D1 K, R1.1, Q2 emitter, D4 anode |
| E | R1.2, Q1 emitter, Q2 base |
| BASE | Q1 base, Q2 collector, R2.1 |
| B | Q1 collector, C1+, U3 VIN |
| 3V3 | U3 VOUT, C2, LOLIN 3V3 pin, U2 VDD, R3.1 |
| VBUS | LOLIN 5V pin, D2 anode |
| REQ | J1.2, J2.2 (Data Request), D2 K, D4 K |
| DATA / RX | J1.5, J2.5, D3 K / LOLIN IO10, R3.2, D3 anode |
| EN | LOLIN EN, U2 reset |

R1 (3.3 Ohm) and Q1/Q2 form a current limiter of 160-230 mA, C1 buffers the WiFi bursts, U3 feeds the ESP from C1 through the 3V3
pin so that C1 is not on VBUS, D2/D4 feed the Data Request pins from USB or from the meter.
