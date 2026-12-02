# v3.1 verification before a prototype (2026-12-02)

Script: `sim/verify_v31.py`, output: `sim/verify_v31_results.txt`. Board: `pcb/v3.1/smartmeter-v3.1.kicad_pcb`.

## Result in short
| Check | Result |
|---|---|
| Board netlist against the intended schematic (11 nets, all pads) | identical |
| Copper: unconnected / short / clearance (pcbnew DRC) | none; only the v3 courtyard overlap U1/H3 |
| Pinouts BD140, BC557, MCP120, MCP1825S (TO-220), diodes | correct for the footprints |
| Firmware pins: P1 RX = GPIO10 (pad U1.6), RX inverted, EN = supervisor | match the board |
| Meter mode, own LDO, normal/no power save/no 802.11b stress, C1 6800 or 10 000 uF, worst corner | 0 resets; VDD stays at the LDO output (>= 3.22 V) |
| Margin of 6800 uF in the harshest realistic case (no power save, poor link, no 802.11b) | VB >= 3.48 V vs 3.42 V needed: 0.06 V margin; 10 000 uF: 0.2 V |
| 802.11b at 1 Mbit/s with 7 retries (firmware switches 802.11b off) | resets, also with the v3 design |
| Series Schottky in the U3 input (to stop USB back-feed) | fails the worst-case meter corner (2 resets): not usable |
| USB-only start (with D2 -> REQ, D4 added) | peak limited to the ME6211 limit (~0.5 A) for ~40-110 ms; C1 is not charged from USB through the limiter |

## USB-only start: finding and fix
The LDO has no reverse-current protection (datasheet MCP1825S). With USB only, C1 is empty and the 3V3 rail comes from the
ME6211 on the LOLIN; while B < 3V3 - 0.55 V the body diode of U3 charges C1 from that rail, limited only by the ME6211 current limit
(500 mA, foldback value not verified: search results 50-120 mA). In the first v3.1 board D2 also fed A, so VBUS -> D2 -> A -> R1/Q1 added
160-230 mA: model peak 0.66-0.69 A for 30-90 ms, too much for a 500 mA port.
Fix in the board: the Data Request pins are a separate net REQ fed from VBUS through D2 and from A through the new diode D4
(all 1N5817). USB then only loads the ME6211: peak 0.5 A at most for 40-110 ms (model), C1 ends at 2.75 V until the meter is connected.
The model parameters (body diode 0.55 V + 0.3 ohm, foldback shape) are assumed: measure the USB current on the prototype.

## Other numbers
- R1 0.08-0.17 W of 0.6 W. Limiter 158-227 mA (hot/cold), under the DSMR 250 mA.
- BD140 at a continuous short on B: 0.7-1.2 W, about 70-120 K above ambient (free air): fine in operation, too hot in a long short (same as v3).
- U3: 0.25-0.39 W at the 0.35 A burst, +15-23 K; average 0.04-0.07 W.
- Diodes: D1, D2, D4 = 1N5817 (1 A), D3 = BAT85 (signal). Data Request level: A - Vf(D4, 10 mA ~0.2 V) = about 4.3-4.5 V in meter mode, VBUS - 0.2 V = 4.8 V on USB.
- C1: BOM 6800 uF (16 x 25 mm); the footprint reserves room for 10 000 uF up to 18 x 35,5 mm.
- Tracks: all power tracks 0.5-0.8 mm (1.5-2 A at 10 K); signals 0.3 mm (1 A).
- C1 hold-up after the meter drops out: about 100 ms (6800 uF -20 %, 40 mA).
