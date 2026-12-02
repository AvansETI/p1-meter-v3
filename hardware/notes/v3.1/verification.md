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
| USB-only start | **not solved completely**, see below |

## Finding: USB-only start still has an inrush through U3
The LDO has no reverse-current protection (datasheet MCP1825S, nothing on reverse current). With USB only, C1 is empty and
the 3V3 rail comes from the ME6211 on the LOLIN. While B < 3V3 - 0.55 V the body diode of U3's pass element charges C1 from
that 3V3 rail, limited only by the ME6211 current limit (500 mA, foldback value not verified: search results 50-120 mA), on top
of the 160-230 mA that flows VBUS -> D2 -> A -> R1/Q1 into C1. Model: USB peak 0.66-0.69 A for ~30-60 ms (6800 uF) /
~40-90 ms (10 000 uF) before the rail reaches 3.3 V and the ESP is released 150 ms later. A USB 2.0 port with a 500 mA limit may
fold back. It is bounded (ME6211 + limiter) and not the unlimited inrush of v3, but not zero.
Variant 'REQ' (D2 feeds only the Data Request pin through an extra diode from A, C1 not charged from USB): peak = ME6211 limit (~0.5 A).
Only a prototype measurement settles the ME6211 foldback; the model parameters (body diode 0.55 V + 0.3 ohm) are assumed.

## Other numbers
- R1 0.08-0.17 W of 0.6 W. Limiter 158-227 mA (hot/cold), under the DSMR 250 mA.
- BD140 at a continuous short on B: 0.7-1.2 W, about 70-120 K above ambient (free air): fine in operation, too hot in a long short (same as v3).
- U3: 0.25-0.39 W at the 0.35 A burst, +15-23 K; average 0.04-0.07 W.
- D2 BAT85: 200 mA continuous rating, limiter up to 227 mA in USB charging / overload (D1 1N5817 is rated 1 A).
- Tracks: all power tracks 0.5-0.8 mm (1.5-2 A at 10 K); signals 0.3 mm (1 A).
- C1 hold-up after the meter drops out: about 100 ms (6800 uF -20 %, 40 mA).
