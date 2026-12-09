# v3.1.1 verification before a prototype (2026-12-02)

Script: `../sim/verify_v31.py`, output: `../sim/verify_v31_results.txt`. Board: `../pcb/smartmeter-v3.1.1.kicad_pcb`.

## Result in short
| Check | Result |
|---|---|
| Board netlist against the intended schematic (11 nets, all pads) | identical |
| Copper: unconnected / short / clearance (pcbnew DRC) | none; only the v3 courtyard overlap U1/H3 |
| Pinouts BD140, BC557, MCP100/MCP120, MCP1825S (TO-220), diodes | correct for the footprints |
| Firmware pins: P1 RX = GPIO10 (pad U1.6), RX inverted, EN = supervisor | match the board |
| Meter mode, own LDO, normal/no power save/no 802.11b stress, C1 6800 or 10 000 uF, worst corner | 0 resets; VDD stays at the LDO output (>= 3.22 V) |
| Margin of 6800 uF in the harshest realistic case (no power save, poor link, no 802.11b) | VB >= 3.48 V vs 3.42 V needed: 0.06 V margin; 10 000 uF: 0.2 V |
| 802.11b at 1 Mbit/s with 7 retries (firmware switches 802.11b off) | resets, also with the v3 design |
| Series Schottky in the U3 input (to stop USB back-feed) | fails the worst-case meter corner (2 resets): not usable |
| USB-only start (with D2 -> REQ, D4 added) | peak limited to the ME6211 limit (~0.5 A) for ~40-110 ms; C1 is not charged from USB through the limiter |

## USB-only start: finding and fix
The LDO has no reverse-current protection (datasheet MCP1825S). With USB only, C1 is empty and the 3V3 rail comes from the
ME6211 on the LOLIN; while B < 3V3 - 0.55 V the body diode of U3 charges C1 from that rail, limited only by the ME6211 current limit
(datasheet: 500 mA max, short-circuit 70 mA typ, foldback curve not given). In the first v3.1 board D2 also fed A, so VBUS -> D2 -> A -> R1/Q1 added
160-230 mA: model peak 0.66-0.69 A for 30-90 ms, too much for a 500 mA port.
Fix in the board: the Data Request pins are a separate net REQ fed from VBUS through D2 and from A through the new diode D4
(all 1N5817). USB then only loads the ME6211: peak 0.5 A at most for 40-110 ms (model), C1 ends at 2.75 V until the meter is connected.
The model parameters (body diode 0.55 V + 0.3 ohm, foldback shape between 70 mA and 500 mA) are assumed: measure the USB current on the prototype.

## Other numbers
- R1 0.08-0.17 W of 0.6 W. Limiter 158-227 mA (hot/cold), under the DSMR 250 mA.
- BD140 at a continuous short on B: 0.7-1.2 W, about 70-120 K above ambient (free air): fine in operation, too hot in a long short (same as v3).
- U3: 0.25-0.39 W at the 0.35 A burst, +15-23 K; average 0.04-0.07 W.
- Diodes: D1-D4 = 1N5817 (1 A). Data Request level: A - Vf(D4, 10 mA ~0.2 V) = about 4.3-4.5 V in meter mode, VBUS - 0.2 V = 4.8 V on USB.
- C1: BOM 10 000 uF (18 x 35.5 mm, footprint courtyard 18.6 x 36.1 mm); 6800 uF (16 x 25 mm) also works, margin 0.06 V against 0.2 V with 10 000 uF.
- Tracks: all power tracks 0.5-0.8 mm (1.5-2 A at 10 K); signals 0.3 mm (1 A).
- C1 hold-up after the meter drops out: about 100 ms with 6800 uF -20 %, about 150 ms with 10 000 uF -20 % (40 mA).

## Checked against the sources (2026-12-02)
- **Data Request level** (DSMR P1 companion standard 5.0.2, par. 5.7.1 and table 5.8; 4.2.2 table 4-1): HIGH 4.0-5.5 V, 4-10 mA, never pulled
  low. Ours: REQ = A - Vf(D4) = 4.54 V typ, 4.19 V worst (meter 4.9 V, 0.85 ohm cable, 170 mA), 4.09 V worst with a cold D4: **meets 4.0 V, but
  the worst-case margin is only 0.1-0.2 V**. On USB: >= 4.5 V.
- **P1 power** (5.0.2 par. 5.3): 4.9-5.5 V, continuous 250 mA, overload trip 260-300 mA with fold-back, short-circuit <= 50 mA.
  Our draw: limiter 158-227 mA + Data Request <= 10 mA = up to ~240 mA (cold, high Vbe): inside 250 mA but with little margin.
  **DSMR 4.2.2 meters supply only 100 mA** (par. 4.2, "current limiting"): charging an empty C1 draws 160-230 mA for ~0.2-0.3 s there, and
  the average WiFi load must stay below 100 mA (true with power save on, ~40-60 mA; not without it). Same behaviour as v3; not tested on such a meter.
- **Data line** (5.0.2 par. 5.7.2): open collector, inverted, LOW <= 1.0 V (typ 0.2 V), the OSM sources <= 5 mA (our 2.2 kohm to 3.3 V: 1.5 mA).
  The standard has the pull-up on the OSM side, so a compliant meter does not pull the line up to 5 V by itself. D3 therefore only protects against
  non-compliant meters, and it adds its forward voltage (1N5817 at 1.5 mA: ~0.1 V, extrapolated from the datasheet curve, see the D3 section; BAT85 was ~0.3 V) to the low level: RX low = Vol + Vf(D3) = ~0.3 V typ, ~1.1 V at the standard's
  maximum Vol of 1.0 V, against an ESP32-C3 VIL of 0.25 x VDD = 0.83 V. Fine with typical meters, not guaranteed at the standard's worst case.
- **ME6211C33 on the LOLIN** (Micro One datasheet V30, ME6211C33 SOT-23-5): max output current 500 mA, absolute maximum 600 mA, short-circuit
  current 70 mA typ (VOUT = 0), dropout 120 mV at 100 mA / 260 mV at 200 mA; foldback is mentioned but the current-versus-output-voltage curve beyond
  500 mA is not given. So the USB-peak model has a verified lower anchor (70 mA) and upper anchor (500 mA typ) with an assumed shape in between.

## D3 = 1N5817 (2026-12-09)

- BAT85S-TR (Farnell 1612329) is only sold per 50000, BAT85S-TAP (2889133) is no longer manufactured, BAT85,113 is end-of-life. D3 is now the same 1N5817 as D1, D2 and D4.
- The 1N5817 has DO-41 leads (about 0.86 mm) that do not fit the old 0.8 mm DO-35 holes, so the D3 footprint is now DO-41 with 7.62 mm pitch (pad 2.2 mm, drill 1.1 mm), same as D4. Pad centres did not move.
- The larger pad 1 collided with the 3V3 track on B.Cu; that track (R3 pad 1 to U2 pin 2) was re-routed one 45 degree step to the right. DRC afterwards: 0 unconnected, errors only the old H3/U1 courtyard overlap and a 0.03 mm courtyard overlap D3/U2 (bodies and pads are clear).
- Electrical, from the Vishay datasheet (document 88525, revision 01-Jul-2020):
  - Forward voltage: guaranteed 0.45 V max at 1 A only. Fig. 3 (typical, 25 C) reads about 0.17 V at 10 mA and 0.27 V at 100 mA; the graph stops at 10 mA, so at 1.5 mA (~0.8 decade lower, ~0.1 V per decade) Vf is about 0.1 V, extrapolated. BAT85 was ~0.3 V, so RX low improves by ~0.2 V (RX low ~0.3 V typ, ~1.1 V at the standard's maximum Vol of 1.0 V; ESP32-C3 VIL 0.83 V, so the worst case is still not guaranteed, as before).
  - Reverse leakage: guaranteed 1 mA max at the rated 20 V and 25 C (10 mA at 100 C); nothing is guaranteed at the ~1.7 V that D3 sees when a non-compliant meter holds the data line at 5 V. Fig. 4 (typical, 8.5 % of rated voltage): about 5 uA at 25 C, about 0.12 mA at 75 C, about 2 mA at 125 C. Across R3 (2.2 kohm) that is 0.01 V at 25 C and 0.26 V at 75 C (RX ~3.56 V, at the ESP32-C3 limit of 3.6 V); at 125 C it would exceed the limit.
  - Conclusion: fine for a compliant meter at any temperature, and for a non-compliant 5 V meter up to about 60 C inside the enclosure. A BAT85 (nA leakage) would have been better for this one case; it is not orderable at Farnell. To verify on the prototype: RX high level with a meter that holds the line at 5 V, warm.
