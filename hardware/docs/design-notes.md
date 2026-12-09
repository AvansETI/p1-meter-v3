# v3.1.1 design notes

## Goal
Fix the USB-only start of v3.0: its 10 000 uF buffer capacitor C1 hung on the VBUS (5V) pin of the LOLIN, so plugging in USB
charged C1 straight from the host (USB allows about 10 uF). In v3.1.1 C1 is no longer on VBUS.

## Topology
- Meter 5 V -> D1 -> A -> current limiter (R1 3.3 Ohm, Q1 BD140, Q2 BC557, R2) -> B (C1) -> **U3 (MCP1825S-3.3, TO-220)** -> 3V3 pin of the LOLIN.
  The LOLIN regulator (ME6211) is bypassed in meter mode; its 5V pin (VBUS) only goes to D2.
- USB only: the ME6211 on the LOLIN powers the ESP from VBUS. D2 (VBUS -> REQ) feeds the Data Request pins, so USB does not charge C1
  through the limiter. C1 charges only through the body diode of U3 up to about 2.75 V; the USB current is limited by the ME6211.
- Data Request pins (J1/J2 pin 2) form net REQ: fed from A through D4 and from VBUS through D2 (DSMR: 4.0-5.5 V, 4-10 mA).
- U2 (MCP100-300, trip 2.85-3.0 V, push-pull; MCP120-300 open drain also fits) holds the ESP in reset while 3V3 is low; R3/D3 pull the inverted P1 data line to RX (GPIO10).
- Status: the WS2812B on the LOLIN (IO7). The external RGB led of v3.0 was dropped (IO3/IO1/IO0 are free).

## Decisions
- C1 stays at most 10 000 uF; the BOM has 10 000 uF (Panasonic EEUFC1A103, 18 x 35.5 mm; changed from 6800 uF on 2026-12-09 because no 6800 uF type was orderable per piece), the footprint takes 18 x 35.5 mm. The can lies flat (leads bent).
- Resistors and diodes lie flat; nothing sits under the LOLIN module (about 8 mm free below it, flat underside).
- D1-D4 are all 1N5817 (D3 changed from BAT85 on 2026-12-09: BAT85 not orderable at Farnell; D3 footprint is now DO-41, drill 1.1 mm).
- Board size, holes, RJ12 sockets and LOLIN position are unchanged from v3.0.

## Rejected options
- Ideal-diode IC between C1 and VBUS: MAX40200 SOT-23-5 is about 0.2 Ohm, the 0.085 Ohm WLP version (0.35 mm pitch) is outside what JLCPCB
  places reliably; a plain Schottky or a MOSFET soft start failed the worst-case simulation.
- Schottky diode in series with the LDO input (to stop the back-feed from the 3V3 rail into C1): fails the worst-case meter corner.
- Axial electrolytic capacitor: no axial 6800/10 000 uF 10 V type found; radial parts are the common choice.

## Open
- Prototype measurements: USB current at plug-in, current drawn by U3 without USB, USB <-> meter transition, VDD during the WiFi start.
- Enclosure (see [`../../enclosure`](../../enclosure)): about 18 mm high for the lying C1, window or light pipe above the LOLIN LED.
- Known limits, not changed: DSMR 4.2.2 meters supply only 100 mA; D3 adds about 0.3 V to the data low level ([`verification.md`](verification.md)).
