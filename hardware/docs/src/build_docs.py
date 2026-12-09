"""Builds the hardware design documents (English and Dutch PDF) and bom/bom-v3.1.1.csv from one source.

Usage:  python3 build_docs.py            (needs a headless Chromium: CHROME env var or the Playwright cache)
Output: ../smartmeter-v3.1.1-hardware-en.pdf, ../smartmeter-v3.1.1-hardware-nl.pdf, ../../bom/bom-v3.1.1.csv
"""

import base64
import csv
import glob
import html
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from schematic import schematic, total_schematic  # noqa: E402

DOCS = os.path.abspath(os.path.join(HERE, ".."))
BOM_CSV = os.path.abspath(os.path.join(HERE, "..", "..", "bom", "bom-v3.1.1.csv"))
VERSION = "3.1.1"
DATE = "2026-12-02"

# ---------------------------------------------------------------------------------------------- BOM (single source)
# ref, qty, value (en, nl), package (en, nl), part, alternative, remark (en, nl)
BOM = [
    (
        "U1",
        1,
        ("LOLIN C3 Mini v2.1.0", "LOLIN C3 Mini v2.1.0"),
        ("2x 1x8 header, 2.54 mm", "2x 1x8 header, 2,54 mm"),
        "WEMOS/LOLIN C3 Mini v2.1.0",
        "-",
        (
            "Has its own ME6211C33 regulator and a WS2812B status LED (IO7)",
            "Heeft een eigen ME6211C33-regelaar en een WS2812B-statusled (IO7)",
        ),
    ),
    (
        "-",
        2,
        ("Female header 1x8", "Female header 1x8"),
        ("2.54 mm", "2,54 mm"),
        "Multicomp Pro 2212S-08SG-85 (Farnell 1593463)",
        "Generic",
        (
            "Re-used from the rev 2.1 kit (D1 mini); about 8 mm between board and module",
            "Hergebruik uit de rev 2.1-kit (D1 mini); ca. 8 mm tussen print en module",
        ),
    ),
    (
        "U2",
        1,
        ("Voltage supervisor 2.925 V (-300), push-pull, active low", "Spanningsbewaker 2,925 V (-300), push-pull, actief laag"),
        ("TO-92", "TO-92"),
        "Microchip MCP100-300DI/TO (Farnell 1332051)",
        "Microchip MCP120-300DI/TO (open drain)",
        ("Pin order RST-VDD-VSS ('D' bondout, not 'HI'); push-pull output, datasheet DS11187F", "Pinvolgorde RST-VDD-VSS ('D'-aansluiting, niet 'HI'); push-pull uitgang, datasheet DS11187F"),
    ),
    (
        "U3",
        1,
        (
            "LDO 3.3 V 500 mA, dropout 0.21 V typ at 500 mA",
            "LDO 3,3 V 500 mA, dropout 0,21 V typ bij 500 mA",
        ),
        ("TO-220-3", "TO-220-3"),
        "Microchip MCP1825S-3302E/AB (Farnell 1578403)",
        "MCP1825S-3302E/DB (SOT-223, other footprint)",
        (
            "Feeds the 3V3 pin of the LOLIN from C1; pin 1 VIN, 2 GND (tab), 3 VOUT",
            "Voedt de 3V3-pin van de LOLIN uit C1; pin 1 VIN, 2 GND (tab), 3 VOUT",
        ),
    ),
    (
        "C2",
        1,
        ("1 uF 10 V (ceramic X7R or tantalum)", "1 uF 10 V (keramisch X7R of tantaal)"),
        ("Radial, 2.5 mm pitch", "Radiaal, steek 2,5 mm"),
        "Kemet C320C105K5N5TA, 1 uF 50 V (Farnell 2752828)",
        "Generic",
        (
            "Output capacitor of U3, close to U3. Check the body of the Kemet against the 4.0 x 2.5 mm footprint",
            "Uitgangscondensator van U3, dicht bij U3. Controleer de behuizing van de Kemet tegen de footprint van 4,0 x 2,5 mm",
        ),
    ),
    (
        "Q1",
        1,
        ("BD140-16 (PNP)", "BD140-16 (PNP)"),
        ("TO-126, upright", "TO-126, staand"),
        "STMicroelectronics BD140-16 (Farnell 1084566)",
        "onsemi BD14016STU",
        ("Pass transistor of the limiter", "Doorlaattransistor van de stroombegrenzer"),
    ),
    (
        "Q2",
        1,
        ("BC557B (PNP)", "BC557B (PNP)"),
        ("TO-92", "TO-92"),
        "Multicomp Pro BC557B (Farnell 1574384)",
        "CDIL TBC557B, onsemi BC557BTA",
        ("Current sense transistor", "Meettransistor voor de stroomgrens"),
    ),
    (
        "D1, D2, D4",
        3,
        ("1N5817 Schottky", "1N5817 Schottky"),
        (
            "DO-41, lying, 10.16 mm pitch (D1), 7.62 mm (D2, D4)",
            "DO-41, liggend, steek 10,16 mm (D1), 7,62 mm (D2, D4)",
        ),
        "Vishay 1N5817-E3/54 (Farnell 1836088)",
        "-",
        (
            "Stripe = K. D1: meter 5 V to A. D2: anode on the 5V pin (VBUS) of the LOLIN, K on REQ. D4: anode on A, K on REQ",
            "Streep = K. D1: meter 5 V naar A. D2: anode aan de 5V-pin (VBUS) van de LOLIN, K aan REQ. D4: anode aan A, K aan REQ",
        ),
    ),
    (
        "D3",
        1,
        ("1N5817 Schottky", "1N5817 Schottky"),
        ("DO-41, lying, 7.62 mm pitch", "DO-41, liggend, steek 7,62 mm"),
        "Vishay 1N5817-E3/54 (Farnell 1836088)",
        "-",
        (
            "Stripe = K (DATA). Signal duty only (~1.5 mA)",
            "Streep = K (DATA). Alleen signaalgebruik (~1,5 mA)",
        ),
    ),
    (
        "R1",
        1,
        ("3.3 Ohm 1% 0.6 W", "3,3 Ohm 1% 0,6 W"),
        ("DIN0207, 10.16 mm pitch, lying", "DIN0207, steek 10,16 mm, liggend"),
        "Yageo MF0207FTE52-3R30 (Farnell 3133537)",
        "Vishay MBB0207 3.3 Ohm 1%",
        (
            "Sets the current limit; not 5% or 1 W size",
            "Bepaalt de stroomgrens; geen 5% of 1 W-formaat",
        ),
    ),
    (
        "R2",
        1,
        ("560 Ohm (470-1000 Ohm allowed)", "560 Ohm (470-1000 Ohm toegestaan)"),
        ("DIN0207, 7.62 mm pitch, lying", "DIN0207, steek 7,62 mm, liggend"),
        "Vishay MRS25000C5600FCT00 (Farnell 9469036)",
        "Yageo MF0207FTE52-560R, 1 kOhm",
        ("", ""),
    ),
    (
        "R3",
        1,
        ("2.2 kOhm 1%", "2,2 kOhm 1%"),
        ("DIN0207, 7.62 mm pitch, lying", "DIN0207, steek 7,62 mm, liggend"),
        "Yageo MF0207FTE52-2K2 (Farnell 3496877)",
        "-",
        ("Pull-up of the P1 data line", "Pull-up van de P1-datalijn"),
    ),
    (
        "C1",
        1,
        ("6800 uF 10 V 105 C low-ESR", "6800 uF 10 V 105 C low-ESR"),
        (
            "Radial 16 x 25 mm, 7.5 mm pitch, lying (leads bent 90 degrees)",
            "Radiaal 16 x 25 mm, steek 7,5 mm, liggend (pootjes 90 graden omgebogen)",
        ),
        "Panasonic EEUFC1A682S (Farnell 3347109)",
        "Panasonic EEU-FK1A682, Rubycon 10YXJ6800M16X25",
        (
            "The FC series is about 31.5 mm tall; check that it fits the lying footprint. The board has room for 10 000 uF up to 18 x 35.5 mm (e.g. Panasonic EEU-FC1A103, Nichicon UPS1A103MHD); + = square pad, - on the side of the stripe",
            "De FC-serie is ca. 31,5 mm hoog; controleer of hij op de liggende footprint past. De print heeft ruimte voor 10 000 uF tot 18 x 35,5 mm (bijv. Panasonic EEU-FC1A103, Nichicon UPS1A103MHD); + = vierkante pad, - aan de kant van de streep",
        ),
    ),
    (
        "J1, J2",
        2,
        ("RJ12 6P6C board socket", "RJ12 6P6C printbus"),
        ("Molex 95001 series, 6 circuits, right angle, 13.21 mm wide", "Molex 95001-serie, 6 contacten, haaks, 13,21 mm breed"),
        "Molex 95001 series (Farnell 1536490)",
        "Amphenol 54601-906WPLF (same footprint)",
        (
            "Same pattern as the footprint: pitch 1.27, rows 2.54, mounting holes 3.25 mm at 10.16 mm; contact holes 0.90 mm as Molex advises",
            "Zelfde patroon als de footprint: steek 1,27, rijen 2,54, montagegaten 3,25 mm op 10,16 mm; gaten voor de contacten 0,90 mm zoals Molex adviseert",
        ),
    ),
    (
        "-",
        1,
        ("RJ12 cable 6P6C straight", "RJ12-kabel 6P6C recht"),
        ("-", "-"),
        "Amphenol MP-5FRJ12STWS-002",
        "-",
        ("Re-used from the rev 2.1 kit", "Hergebruik uit de rev 2.1-kit"),
    ),
    (
        "-",
        1,
        ("PCB SmartMeter v3.1.1", "Printplaat SmartMeter v3.1.1"),
        ("66.3 x 47.2 mm, 2 layers, 1.6 mm", "66,3 x 47,2 mm, 2 lagen, 1,6 mm"),
        "JLCPCB (Gerbers in hardware/gerbers)",
        "-",
        ("", ""),
    ),
]


def write_bom_csv():
    with open(BOM_CSV, "w", newline="") as f:
        w = csv.writer(f, delimiter=";")
        w.writerow(
            [
                "Ref",
                "Qty",
                "Value",
                "Package / footprint",
                "Manufacturer and part number",
                "Alternative",
                "Remark",
            ]
        )
        for ref, q, v, p, mpn, alt, rem in BOM:
            w.writerow([ref, q, v[0], p[0], mpn, alt, rem[0]])


# ---------------------------------------------------------------------------------------------- texts
def img(name):
    with open(os.path.join(DOCS, name), "rb") as f:
        return "data:image/png;base64," + base64.b64encode(f.read()).decode()


T = {
    "en": dict(
        lang="en",
        title="SmartMeter v3.1.1 - hardware design, parts list and assembly guide",
        sub="P1-Smartmeter v3.1.1 · ESP32-C3 · Lectoraat Smart Energy",
        ver=f"Version 3.1.1 · {DATE} · first prototype",
        toc_h="Contents",
        h=[
            "1 Introduction",
            "2 Operation",
            "3 Schematic",
            "4 Design calculations and verification",
            "5 Printed circuit board",
            "6 Parts list (BOM)",
            "7 Assembly guide",
            "8 Test procedure for the first prototype",
            "9 Limits and open points",
            "10 References",
            "Appendix A Complete schematic",
        ],
        s_cols=("Ref", "Qty", "Value", "Package", "Part", "Alternative", "Remark"),
        sch=dict(),
        fig_sch="Figure 1 - Schematic (nets with the same name are connected).",
        fig_top="Figure 2 - Top side (components) with silkscreen.",
        fig_bot="Figure 3 - Bottom side, viewed from below (mirrored): copper and silkscreen.",
    ),
    "nl": dict(
        lang="nl",
        title="SmartMeter v3.1.1 - hardwareontwerp, onderdelenlijst en bestukkingshandleiding",
        sub="P1-Smartmeter v3.1.1 · ESP32-C3 · Lectoraat Smart Energy",
        ver=f"Versie 3.1.1 · {DATE} · eerste prototype",
        toc_h="Inhoud",
        h=[
            "1 Inleiding",
            "2 Werking",
            "3 Schema",
            "4 Ontwerpberekeningen en verificatie",
            "5 Printplaat",
            "6 Onderdelenlijst (BOM)",
            "7 Bestukkingshandleiding",
            "8 Testprocedure voor het eerste prototype",
            "9 Beperkingen en open punten",
            "10 Bronnen",
            "Bijlage A Totaalschema",
        ],
        s_cols=(
            "Ref",
            "Aantal",
            "Waarde",
            "Behuizing",
            "Type",
            "Alternatief",
            "Opmerking",
        ),
        sch=dict(
            p1="1  Meteringang en stroombegrenzer (160-230 mA)",
            j15v="J1/J2 pin 1",
            note1="Q2 meet de spanning over R1 en neemt de basisstroom van Q1 weg (grens ≈ Vbe / R1)",
            p2="2  Voeding van de ESP: eigen LDO op de 3V3-pin",
            note2="U3 regelt C1 (B) af naar 3,3 V",
            p3="3  LOLIN C3 Mini v2.1 op twee 1x8-voetjes",
            u1sub="ESP32-C3 · ME6211C33 (USB) · WS2812B (IO7)",
            p4="4  Data Request (J1/J2 pin 2): vanuit de meter of vanuit USB",
            note4="REQ = A − 0,2 V (meter) of VBUS − 0,2 V (USB): 4,0-5,5 V, 4-10 mA (DSMR)",
            p5="5  Bewaker en P1-datalijn",
            note5="DATA = J1/J2 pin 5, open collector, geïnverteerd", jsub="RJ12 parallel", tnote="Alle netten uit de deelschema's aan elkaar gekoppeld: A, E, BASE, B, 3V3, EN, RX, DATA, REQ, VBUS, GND",
        ),
        fig_sch="Figuur 1 - Schema (netten met dezelfde naam zijn verbonden).",
        fig_top="Figuur 2 - Bovenkant (componenten) met silkscreen.",
        fig_bot="Figuur 3 - Onderkant, van onderen gezien (gespiegeld): koper en silkscreen.",
    ),
}


def safe(c):
    """Escape text but keep the few inline tags used in the tables."""
    c = html.escape(str(c))
    for tag in ("b", "code"):
        c = c.replace(f"&lt;{tag}&gt;", f"<{tag}>").replace(f"&lt;/{tag}&gt;", f"</{tag}>")
    return c


def tbl(rows, head, cls=""):
    out = [
        f'<table class="{cls}"><thead><tr>'
        + "".join(f"<th>{html.escape(h)}</th>" for h in head)
        + "</tr></thead><tbody>"
    ]
    for r in rows:
        out.append(
            "<tr>"
            + "".join(
                f"<td>{safe(c)}</td>"
                for c in r
            )
            + "</tr>"
        )
    out.append("</tbody></table>")
    return "".join(out)


def bom_table(lang):
    i = 0 if lang == "en" else 1
    rows = [
        (ref, q, v[i], p[i], mpn, alt, rem[i]) for ref, q, v, p, mpn, alt, rem in BOM
    ]
    return tbl(rows, T[lang]["s_cols"], "bom")


# ---------------------------------------------------------------------------------------------- content
def body_en():
    t = T["en"]
    return f"""
<h2>{t["h"][0]}</h2>
<p>This document describes the complete hardware of the P1 meter kit <b>SmartMeter v3.1.1</b>: a small board that reads the P1 port of a Dutch
smart meter and sends the telegram over WiFi/MQTT with a LOLIN C3 Mini (ESP32-C3). It replaces the first proof of concept v3.0. It contains the
design (circuit, calculations, verification), the printed circuit board, the parts list and the assembly guide with the test procedure for the first
prototype. The firmware lives in <code>firmware/</code>, the enclosure in <code>enclosure/</code> of the same repository.</p>
<p><b>What changed with respect to v3.0:</b> the 6800-10 000 µF buffer capacitor C1 no longer hangs on the 5V (VBUS) pin of the LOLIN. The ESP is
fed through the 3V3 pin from its own 3.3 V regulator U3, so plugging in USB no longer charges C1 from the USB host. The Data Request pins have their own
net (REQ), the external RGB led was dropped (the WS2812B on the LOLIN is used), resistors and diodes lie flat and nothing sits under the LOLIN.</p>

<h2>{t["h"][1]}</h2>
<ul>
<li><b>Meter mode.</b> The meter supplies 5 V on RJ12 pin 1 (4.9-5.5 V, up to 250 mA for DSMR 5; only 100 mA for DSMR 4). D1 protects against reverse polarity.
A current limiter (R1, Q1, Q2) holds the current at 160-230 mA. C1 (6800 µF) buffers the WiFi transmit bursts of up to 0.35 A. U3 regulates the voltage on C1 down to 3.3 V
for the 3V3 pin of the LOLIN. The Data Request pin (pin 2) is raised through D4. Pin 2 of J2 passes the request to a second device.</li>
<li><b>USB mode.</b> Without meter the LOLIN is powered through USB-C by its own ME6211 regulator. D2 feeds the Data Request pins from VBUS, so that the meter side is
also activated. C1 is not charged from USB through the limiter; it only charges (to about 2.75 V) through the body diode of U3, limited by the regulator of the LOLIN.</li>
<li><b>Both.</b> The highest 3.3 V wins; nothing is damaged. The status is shown with the WS2812B led on the LOLIN (IO7).</li>
<li><b>Supervisor.</b> U2 (MCP100-300) holds the ESP in reset below 3.0 V (at least 150 ms after the supply is good), so the ESP only starts when C1 is charged.</li>
<li><b>P1 data line.</b> The meter output is an open collector and inverted. R3 (2.2 kΩ to 3.3 V) pulls it up; D3 blocks voltages above 3.3 V from a non-compliant meter.
The firmware (<code>P1_RX_PIN</code> 10) inverts the UART.</li>
</ul>

<h2>{t["h"][2]}</h2>
<div class="fig land">{schematic().render()}<div class="cap">{t["fig_sch"]}</div></div>
<p>The complete, connected schematic is in Appendix A.</p>
<h3>Nets</h3>
{
        tbl(
            [
                ("P1_5V", "J1.1, J2.1, D1 anode", "Meter +5 V"),
                ("A", "D1 K, R1.1, Q2 emitter, D4 anode", "After D1"),
                ("E", "R1.2, Q1 emitter, Q2 base", "Limiter sense node"),
                ("BASE", "Q1 base, Q2 collector, R2.1", "Q1 base drive"),
                ("B", "Q1 collector, C1+, U3 VIN", "Buffered supply"),
                ("3V3", "U3 VOUT, C2, LOLIN 3V3 pin, U2 VDD, R3.1", "ESP supply"),
                ("VBUS", "LOLIN 5V pin, D2 anode", "USB 5 V"),
                ("REQ", "J1.2, J2.2, D2 K, D4 K", "Data Request"),
                (
                    "DATA / RX",
                    "J1.5, J2.5, D3 K / LOLIN IO10, R3.2, D3 anode",
                    "P1 data line",
                ),
                ("EN", "LOLIN EN, U2 RST", "Reset"),
                (
                    "GND",
                    "C1-, C2, U3 tab/pin 2, R2.2, U2 VSS, J1/J2 pins 3 and 6, LOLIN GND, mounting holes",
                    "Ground",
                ),
            ],
            ("Net", "Pins", "Function"),
        )
    }

<h2>{t["h"][3]}</h2>
<p>All numbers come from the script <code>hardware/sim/verify_v31.py</code> (results: <code>verify_v31_results.txt</code>) and from the cited datasheets and standards.
Worst case = 4.9 V meter, 0.85 Ω cable, hot (Vbe 0.52 V), C1 −20 %, LDO dropout 0.35 V (max), VOUT −2.5 %, supervisor trip 3.075 V.</p>
{
        tbl(
            [
                (
                    "Current limiter",
                    "I = Vbe(Q2) / R1 = 158 mA (hot) / 188 mA (typ) / 227 mA (cold)",
                    "Below the 250 mA of DSMR 5; R1 dissipates at most 0.17 W of 0.6 W",
                ),
                (
                    "Pass transistor Q1",
                    "0.7-1.2 W at a continuous short on B (free air, about 70-120 K rise)",
                    "Fine in operation; a long short is too hot (same as v3.0)",
                ),
                (
                    "LDO U3",
                    "VOUT 3.3 V ±2.5 %, dropout 0.21 V typ / 0.35 V max at 0.5 A, 0.25-0.39 W at a 0.35 A burst (+15-23 K)",
                    "No heat sink needed; stable with 1 µF",
                ),
                (
                    "Buffer C1, meter mode",
                    "6800 µF: 0 resets in the three realistic WiFi load cases (power save, no power save, poor link without 802.11b); VB minimum 3.48 V against 3.42 V needed (worst case). 802.11b at 1 Mbit/s with 7 retries resets (the firmware switches 802.11b off)",
                    "10 000 µF gives VB 3.63 V (0.2 V margin)",
                ),
                (
                    "Hold-up",
                    "About 100 ms at 40 mA after the meter drops out (6800 µF −20 %)",
                    "Then U2 resets the ESP",
                ),
                (
                    "Data Request level",
                    "REQ = A − Vf(D4): 4.54 V typ, 4.19 V worst, 4.09 V worst with a cold D4; on USB at least 4.5 V",
                    "DSMR 5.0.2: 4.0-5.5 V, 4-10 mA. Margin 0.1-0.2 V",
                ),
                (
                    "Data line",
                    "R3 2.2 kΩ to 3.3 V gives 1.5 mA (OSM max 5 mA); low level RX = Vol + Vf(D3) = 0.5 V typ",
                    "At the standard maximum Vol of 1.0 V the ESP input is not guaranteed low",
                ),
                (
                    "USB-only start",
                    "Peak limited to the ME6211 limit (about 0.5 A) for 40-110 ms; C1 ends at 2.75 V",
                    "ME6211C33: 500 mA max, 70 mA short circuit; foldback curve not given, measure",
                ),
                (
                    "Tracks",
                    "Power 0.5-0.8 mm (1.5-2 A at 10 K), signals 0.3 mm (1 A)",
                    "Clearance 0.25 mm, annular ring 0.4 mm",
                ),
                (
                    "Netlist check",
                    "Board identical to the intended schematic; no unconnected items or shorts (DRC)",
                    "One intended courtyard overlap (LOLIN over mounting hole H3)",
                ),
            ],
            ("Item", "Result", "Remark"),
        )
    }
<p>The P1 supply limits (DSMR 5.0.2 §5.3: 250 mA continuous, trip 260-300 mA with fold-back, short circuit ≤ 50 mA) are respected by the limiter; the kit draws up to about 240 mA
(including the Data Request current) while C1 charges from empty. Meters according to DSMR 4.2.2 supply only 100 mA: the kit then charges slower and the average WiFi
load must stay below 100 mA (true with WiFi power save, which the firmware enables). This was not tested on such a meter.</p>

<h2>{t["h"][4]}</h2>
{
        tbl(
            [
                (
                    "Size",
                    "66.3 × 47.2 mm (same outline, holes and RJ12/LOLIN positions as v3.0)",
                ),
                ("Layers / thickness", "2 layers, 1.6 mm, copper 35 µm (1 oz)"),
                (
                    "Rules",
                    "Track ≥ 0.25 mm (power 0.5-0.8 mm), clearance ≥ 0.25 mm, via 0.7/0.35 mm, THT drill ≥ 0.8 mm",
                ),
                (
                    "Mounting",
                    "3 × M3 (3.2 mm) at (129.8; 33.0), (160.1; 72.9), (101.2; 73.0) [KiCad coordinates]",
                ),
                ("Surface", "Lead-free HASL (hand soldering); solder mask any colour"),
                (
                    "Files",
                    "<code>hardware/pcb/smartmeter-v3.1.1.kicad_pcb</code> (KiCad 7), <code>hardware/gerbers/</code> (7 layers + 2 drill files)",
                ),
            ],
            ("Property", "Value"),
        )
    }
<p>Order at JLCPCB (PCB only, all parts are through-hole): upload the Gerber files as a zip, 2 layers, 66.3 × 47.2 mm, 1.6 mm, HASL lead-free.</p>
<div class="figs"><div class="fig"><img src="{img("pcb-top.png")}"><div class="cap">{
        t["fig_top"]
    }</div></div>
<div class="fig"><img src="{img("pcb-bottom.png")}"><div class="cap">{
        t["fig_bot"]
    }</div></div></div>
<p>Silkscreen: top MNEXT logo, "SmartMeter v3.1.1 ESP32-C3", reference designators, polarity marks. Bottom: MNEXT logo, "P1-Smartmeter v3.1.1" and "Lectoraat Smart Energy".</p>

<h2>{t["h"][5]}</h2>
{bom_table("en")}
<p>Machine readable: <code>hardware/bom/bom-v3.1.1.csv</code>. Order three or four of every part for the prototypes; all parts are common (TME, Mouser, Farnell).</p>

<h2>{t["h"][6]}</h2>
<p><b>Tools:</b> soldering iron (about 330 °C), solder 0.8 mm, side cutters, multimeter, bench supply 5 V with current limit, USB power meter, tweezers.
<b>General rule:</b> solder from the lowest to the tallest part so the board lies flat. Cut the leads after soldering. Pad 1 is square. The silkscreen shows the outline of every part.</p>
{
        tbl(
            [
                (
                    "1",
                    "R1, R2, R3",
                    "Lie the 0207 resistors flat. R1 (3.3 Ω, 10.16 mm pitch) is the 0.6 W type; R2 560 Ω; R3 2.2 kΩ. No polarity.",
                    "Colour code R1 (5 bands): orange-orange-black-silver-brown",
                ),
                (
                    "2",
                    "D3, then D1, D2, D4",
                    "Lie the diodes flat with the <b>stripe (K) towards the square pad</b>. D1-D4 are all the 1N5817 (black, DO-41); D1 has the wider 10.16 mm pitch. Do not swap.",
                    "D1 K at the right end, D2 K at the right, D4 K at the left; follow the silkscreen",
                ),
                (
                    "3",
                    "U2, Q2",
                    "TO-92: flat side as the outline. U2 MCP100 pin 1 (square pad, EN) left. Q2 BC557B: pins C-B-E from the square pad. Do not swap U2 and Q2 (same package).",
                    "Check the marking after soldering",
                ),
                ("4", "C2", "1 µF, no polarity (tantalum: + to the square pad).", ""),
                (
                    "5",
                    "J1, J2",
                    "RJ12 sockets: press flat on the board, solder the two mounting pins and six contacts.",
                    "",
                ),
                (
                    "6",
                    "Sockets for U1",
                    "Two female headers 1x8 for the LOLIN: first solder one pin of each, check alignment with the LOLIN plugged in, then the rest.",
                    "Pin 1 (square) at the lower left, USB-C side at the left edge",
                ),
                (
                    "7",
                    "Q1 (BD140-16)",
                    "TO-126 upright, flat/printed face towards the silkscreen outline, pins E-C-B from the square pad.",
                    "Do not confuse with a BD139 (NPN)",
                ),
                (
                    "8",
                    "U3 (MCP1825S)",
                    "TO-220 upright; pin 1 (VIN) at the square pad, metal tab as in the outline. About 16 mm high.",
                    "No heat sink needed",
                ),
                (
                    "9",
                    "C1",
                    "Lying: bend the leads 90° close to the body (about 2.5 mm), + lead to the <b>square pad</b>; the stripe with the minus sign is on the other side. Body along the board towards the lower edge.",
                    "Room for 18 × 35.5 mm; fix with a drop of silicone glue if desired",
                ),
                (
                    "10",
                    "U1 (LOLIN)",
                    "Plug the LOLIN C3 Mini into the sockets with the <b>USB-C connector at the left edge</b>. Do this after the tests of section 8 (step B).",
                    "",
                ),
            ],
            ("Step", "Parts", "How", "Note"),
        )
    }
<p><b>Check after soldering:</b> look at all joints (shiny cones, no bridges). Measure with a multimeter (power off): 3V3 to GND ≥ 1 kΩ, B to GND (C1 charging, rising), VBUS to GND open,
P1_5V to A (D1 forward ≈ 0.3 V), REQ to A (D4) and REQ to VBUS (D2) diode behaviour, R1 = 3.3 Ω between A and E, R2 = 560 Ω between BASE and GND.</p>

<h2>{t["h"][7]}</h2>
{
        tbl(
            [
                (
                    "A",
                    "No LOLIN, bench supply 5.0 V (limit 250 mA) on J1 pin 1 (+) and pin 3 (−), RJ12 plug or probes.",
                    "Current < 5 mA after C1 is charged; B ≈ 4.5-4.9 V; 3V3 = 3.2-3.4 V; REQ ≈ 4.6-4.9 V unloaded (≥ 4.2 V with a 5-10 mA load); while C1 charges the current is 160-230 mA, never above 250 mA.",
                ),
                (
                    "B",
                    "Plug in the LOLIN, meter supply as in A.",
                    "ESP starts after about 0.3 s; the status led lights; supply current average 40-70 mA, bursts via C1; 3V3 never below 3.2 V (oscilloscope or a 1 s log).",
                ),
                (
                    "C",
                    "Remove the supply; connect USB-C only (USB power meter in line).",
                    "ESP starts; peak USB current at plug-in < 0.5 A (record the peak and the duration); REQ ≈ 4.5-4.9 V; B ends at about 2.7 V.",
                ),
                (
                    "D",
                    "USB connected, then connect the bench supply, then remove USB, and the other way round.",
                    "No reset of the ESP, no heating, no current above 250 mA from the supply.",
                ),
                (
                    "E",
                    "Real meter on J1 (and a second device on J2 if available).",
                    "Telegram every second (DSMR 5) or 10 s (DSMR 4) received; meter current < 250 mA; no meter alarm.",
                ),
                (
                    "F",
                    "Measure and write down: VB minimum during a WiFi burst, 3V3 minimum, USB peak, U3 temperature after 10 minutes.",
                    "Compare with section 4: VB ≥ 3.5 V, 3V3 ≥ 3.2 V, U3 less than 40 K above ambient.",
                ),
            ],
            ("Test", "Action", "Expected"),
        )
    }
<p>If a test fails: switch off at once, look for bridges and wrong polarity (diodes, C1, Q1/Q2 orientation), then see section 9.</p>

<h2>{t["h"][8]}</h2>
<ul>
<li>USB-only start-up peak: the model is anchored on the ME6211C33 datasheet (500 mA max, 70 mA short circuit) but the foldback curve is not published; <b>measure test C</b>.</li>
<li>DSMR 4.2.2 meters supply only 100 mA (start-up draws 160-230 mA for 0.2-0.3 s); the Data Request margin is only 0.1-0.2 V in the worst case.</li>
<li>D3 adds about 0.3 V to the data low level; at the maximum low level the standard allows (1.0 V) the ESP32-C3 input (0.83 V) is not guaranteed low. Typical meters (0.2 V) are fine.</li>
<li>Q1 is too hot in a continuous short circuit on B (same as v3.0). WiFi with 802.11b at 1 Mbit/s and many retries can reset the ESP (the firmware switches 802.11b off).</li>
<li>The enclosure must be about 18 mm high (lying C1) and have a window or light pipe above the LED of the LOLIN.</li>
</ul>

<h2>{t["h"][9]}</h2>
<ul>
<li>DSMR P1 Companion Standard 5.0.2 (Netbeheer Nederland, 2016) and 4.2.2 (2014).</li>
<li>Microchip MCP1825/MCP1825S datasheet (DS22056B); Microchip MCP100/101 (DS11187F); Micro One ME6211 datasheet V30; LOLIN C3 Mini v2.1.0 schematic.</li>
<li>Repository files: <code>hardware/pcb</code>, <code>hardware/gerbers</code>, <code>hardware/bom</code>, <code>hardware/sim</code>, <code>hardware/docs/verification.md</code>, <code>firmware/sm-esp32c3</code>.</li>
</ul>

<div class="land"><h2>Appendix A Complete schematic</h2>
<p>The five panel schematics of chapter 3 joined into one drawing: every net name of the panels is now a wire (A, E, BASE, B, 3V3, EN, RX, DATA, REQ, VBUS, GND).</p>
<div class="fig">{total_schematic().render()}<div class="cap">Figure A1 - Complete schematic of SmartMeter v3.1.1.</div></div></div>
"""


def body_nl():
    t = T["nl"]
    return f"""
<h2>{t["h"][0]}</h2>
<p>Dit document beschrijft de complete hardware van de P1-meterkit <b>SmartMeter v3.1.1</b>: een kleine print die de P1-poort van een Nederlandse slimme meter uitleest en het
telegram via WiFi/MQTT verstuurt met een LOLIN C3 Mini (ESP32-C3). Het vervangt de eerste proof of concept v3.0. Het bevat het ontwerp (schakeling, berekeningen, verificatie),
de printplaat, de onderdelenlijst en de bestukkingshandleiding met de testprocedure voor het eerste prototype. De firmware staat in <code>firmware/</code>, de behuizing in
<code>enclosure/</code> van dezelfde repository.</p>
<p><b>Wat is er veranderd ten opzichte van v3.0:</b> de buffercondensator C1 (6800-10 000 µF) hangt niet meer aan de 5V-pin (VBUS) van de LOLIN. De ESP wordt via de 3V3-pin gevoed uit een eigen
3,3 V-regelaar U3, zodat USB inpluggen C1 niet meer uit de USB-host laadt. De Data Request-pennen hebben een eigen net (REQ), de externe RGB-led is vervallen (de WS2812B op de LOLIN wordt gebruikt),
weerstanden en diodes liggen plat en onder de LOLIN zit niets.</p>

<h2>{t["h"][1]}</h2>
<ul>
<li><b>Meterbedrijf.</b> De meter levert 5 V op RJ12 pin 1 (4,9-5,5 V, tot 250 mA bij DSMR 5; slechts 100 mA bij DSMR 4). D1 beschermt tegen omgekeerde polariteit. Een stroombegrenzer (R1, Q1, Q2) houdt de stroom op 160-230 mA.
C1 (6800 µF) buffert de zendpieken van WiFi tot 0,35 A. U3 regelt de spanning op C1 af naar 3,3 V voor de 3V3-pin van de LOLIN. De Data Request-pin (pin 2) wordt hoog gemaakt via D4. Pin 2 van J2 geeft het verzoek door aan een tweede apparaat.</li>
<li><b>USB-bedrijf.</b> Zonder meter wordt de LOLIN via USB-C gevoed door zijn eigen ME6211-regelaar. D2 voedt de Data Request-pennen vanuit VBUS, zodat ook de meterkant wordt geactiveerd. C1 wordt niet via de begrenzer uit USB geladen;
hij laadt alleen (tot ongeveer 2,75 V) via de interne diode van U3, begrensd door de regelaar van de LOLIN.</li>
<li><b>Beide.</b> De hoogste 3,3 V wint; er gaat niets stuk. De status wordt getoond met de WS2812B-led op de LOLIN (IO7).</li>
<li><b>Bewaker.</b> U2 (MCP100-300) houdt de ESP in reset onder 3,0 V (minimaal 150 ms nadat de voeding goed is), zodat de ESP pas start als C1 geladen is.</li>
<li><b>P1-datalijn.</b> De meteruitgang is open collector en geïnverteerd. R3 (2,2 kΩ naar 3,3 V) trekt de lijn op; D3 blokkeert spanningen boven 3,3 V van een meter die niet aan de norm voldoet. De firmware (<code>P1_RX_PIN</code> 10) inverteert de UART.</li>
</ul>

<h2>{t["h"][2]}</h2>
<div class="fig land">{schematic(T["nl"]["sch"]).render()}<div class="cap">{
        t["fig_sch"]
    }</div></div>
<p>Het complete, aan elkaar gekoppelde schema staat in Bijlage A.</p>
<h3>Netten</h3>
{
        tbl(
            [
                ("P1_5V", "J1.1, J2.1, anode D1", "Meter +5 V"),
                ("A", "K van D1, R1.1, emitter Q2, anode D4", "Na D1"),
                ("E", "R1.2, emitter Q1, basis Q2", "Meetknooppunt begrenzer"),
                ("BASE", "Basis Q1, collector Q2, R2.1", "Basissturing Q1"),
                ("B", "Collector Q1, C1+, VIN U3", "Gebufferde voeding"),
                ("3V3", "VOUT U3, C2, 3V3-pin LOLIN, VDD U2, R3.1", "Voeding ESP"),
                ("VBUS", "5V-pin LOLIN, anode D2", "USB 5 V"),
                ("REQ", "J1.2, J2.2, K van D2, K van D4", "Data Request"),
                (
                    "DATA / RX",
                    "J1.5, J2.5, K van D3 / IO10 LOLIN, R3.2, anode D3",
                    "P1-datalijn",
                ),
                ("EN", "EN LOLIN, RST U2", "Reset"),
                (
                    "GND",
                    "C1-, C2, tab/pin 2 U3, R2.2, VSS U2, J1/J2 pin 3 en 6, GND LOLIN, bevestigingsgaten",
                    "Massa",
                ),
            ],
            ("Net", "Aansluitingen", "Functie"),
        )
    }

<h2>{t["h"][3]}</h2>
<p>Alle getallen komen uit het script <code>hardware/sim/verify_v31.py</code> (resultaten: <code>verify_v31_results.txt</code>) en uit de genoemde datasheets en normen.
Slechtste geval = meter 4,9 V, kabel 0,85 Ω, warm (Vbe 0,52 V), C1 −20 %, LDO-dropout 0,35 V (max), VOUT −2,5 %, bewaker-drempel 3,075 V.</p>
{
        tbl(
            [
                (
                    "Stroombegrenzer",
                    "I = Vbe(Q2) / R1 = 158 mA (warm) / 188 mA (typ) / 227 mA (koud)",
                    "Onder de 250 mA van DSMR 5; R1 dissipeert maximaal 0,17 W van 0,6 W",
                ),
                (
                    "Doorlaattransistor Q1",
                    "0,7-1,2 W bij een blijvende kortsluiting op B (vrije lucht, ca. 70-120 K temperatuurstijging)",
                    "In bedrijf geen probleem; een lange kortsluiting is te heet (zelfde als v3.0)",
                ),
                (
                    "LDO U3",
                    "VOUT 3,3 V ±2,5 %, dropout 0,21 V typ / 0,35 V max bij 0,5 A, 0,25-0,39 W bij een piek van 0,35 A (+15-23 K)",
                    "Geen koelplaat nodig; stabiel met 1 µF",
                ),
                (
                    "Buffer C1, meterbedrijf",
                    "6800 µF: 0 resets in de drie realistische WiFi-belastingen (stroombesparing, zonder stroombesparing, slechte verbinding zonder 802.11b); VB minimaal 3,48 V tegen 3,42 V nodig (slechtste geval). 802.11b op 1 Mbit/s met 7 herhalingen geeft resets (de firmware schakelt 802.11b uit)",
                    "10 000 µF geeft VB 3,63 V (0,2 V marge)",
                ),
                (
                    "Overbrugging",
                    "Ongeveer 100 ms bij 40 mA nadat de meter wegvalt (6800 µF −20 %)",
                    "Daarna reset U2 de ESP",
                ),
                (
                    "Data Request-niveau",
                    "REQ = A − Vf(D4): 4,54 V typ, 4,19 V slechtste geval, 4,09 V met een koude D4; op USB minimaal 4,5 V",
                    "DSMR 5.0.2: 4,0-5,5 V, 4-10 mA. Marge 0,1-0,2 V",
                ),
                (
                    "Datalijn",
                    "R3 2,2 kΩ naar 3,3 V geeft 1,5 mA (OSM max 5 mA); laag niveau RX = Vol + Vf(D3) = 0,5 V typ",
                    "Bij het door de norm toegestane maximum Vol van 1,0 V is de ESP-ingang niet gegarandeerd laag",
                ),
                (
                    "USB-only start",
                    "Piek begrensd door de limiet van de ME6211 (ca. 0,5 A) gedurende 40-110 ms; C1 eindigt op 2,75 V",
                    "ME6211C33: 500 mA max, 70 mA kortsluitstroom; foldback-curve niet gegeven, meten",
                ),
                (
                    "Sporen",
                    "Voeding 0,5-0,8 mm (1,5-2 A bij 10 K), signalen 0,3 mm (1 A)",
                    "Afstand 0,25 mm, ringbreedte 0,4 mm",
                ),
                (
                    "Netlijstcontrole",
                    "Print identiek aan het bedoelde schema; geen onverbonden delen of kortsluitingen (DRC)",
                    "Eén bedoelde courtyard-overlap (LOLIN boven bevestigingsgat H3)",
                ),
            ],
            ("Onderwerp", "Resultaat", "Opmerking"),
        )
    }
<p>De limieten van de P1-voeding (DSMR 5.0.2 §5.3: 250 mA continu, afschakeling 260-300 mA met foldback, kortsluiting ≤ 50 mA) worden door de begrenzer gerespecteerd; de kit trekt maximaal ongeveer 240 mA
(inclusief de Data Request-stroom) tijdens het laden van een lege C1. Meters volgens DSMR 4.2.2 leveren slechts 100 mA: de kit laadt dan langzamer en de gemiddelde WiFi-belasting moet onder 100 mA blijven
(waar met WiFi-stroombesparing, die de firmware inschakelt). Dit is niet getest op zo'n meter.</p>

<h2>{t["h"][4]}</h2>
{
        tbl(
            [
                (
                    "Afmetingen",
                    "66,3 × 47,2 mm (zelfde omtrek, gaten en posities van RJ12 en LOLIN als v3.0)",
                ),
                ("Lagen / dikte", "2 lagen, 1,6 mm, koper 35 µm (1 oz)"),
                (
                    "Regels",
                    "Spoor ≥ 0,25 mm (voeding 0,5-0,8 mm), afstand ≥ 0,25 mm, via 0,7/0,35 mm, THT-boor ≥ 0,8 mm",
                ),
                (
                    "Bevestiging",
                    "3 × M3 (3,2 mm) op (129,8; 33,0), (160,1; 72,9), (101,2; 73,0) [KiCad-coördinaten]",
                ),
                (
                    "Afwerking",
                    "Loodvrije HASL (handsolderen); soldeermasker in een kleur naar keuze",
                ),
                (
                    "Bestanden",
                    "<code>hardware/pcb/smartmeter-v3.1.1.kicad_pcb</code> (KiCad 7), <code>hardware/gerbers/</code> (7 lagen + 2 boorbestanden)",
                ),
            ],
            ("Eigenschap", "Waarde"),
        )
    }
<p>Bestellen bij JLCPCB (alleen de print, alle onderdelen zijn through-hole): upload de Gerbers als zip, 2 lagen, 66,3 × 47,2 mm, 1,6 mm, loodvrije HASL.</p>
<div class="figs"><div class="fig"><img src="{img("pcb-top.png")}"><div class="cap">{
        t["fig_top"]
    }</div></div>
<div class="fig"><img src="{img("pcb-bottom.png")}"><div class="cap">{
        t["fig_bot"]
    }</div></div></div>
<p>Silkscreen: boven MNEXT-logo, "SmartMeter v3.1.1 ESP32-C3", onderdeelaanduidingen en polariteitsmarkeringen. Onder: MNEXT-logo, "P1-Smartmeter v3.1.1" en "Lectoraat Smart Energy".</p>

<h2>{t["h"][5]}</h2>
{bom_table("nl")}
<p>Machineleesbaar: <code>hardware/bom/bom-v3.1.1.csv</code> (Engels). Bestel van elk onderdeel drie of vier stuks voor de prototypes; alle onderdelen zijn gangbaar (TME, Mouser, Farnell).</p>

<h2>{t["h"][6]}</h2>
<p><b>Gereedschap:</b> soldeerbout (ca. 330 °C), soldeer 0,8 mm, zijsnijtang, multimeter, labvoeding 5 V met stroombegrenzing, USB-stroommeter, pincet.
<b>Algemene regel:</b> soldeer van laag naar hoog, zodat de print plat ligt. Knip de pootjes na het solderen af. Pad 1 is vierkant. De silkscreen toont de omtrek van elk onderdeel.</p>
{
        tbl(
            [
                (
                    "1",
                    "R1, R2, R3",
                    "Leg de 0207-weerstanden plat. R1 (3,3 Ω, steek 10,16 mm) is het 0,6 W-type; R2 560 Ω; R3 2,2 kΩ. Geen polariteit.",
                    "Kleurcode R1 (5 banden): oranje-oranje-zwart-zilver-bruin",
                ),
                (
                    "2",
                    "D3, daarna D1, D2, D4",
                    "Leg de diodes plat met de <b>streep (K) naar de vierkante pad</b>. D1 t/m D4 zijn allemaal de 1N5817 (zwart, DO-41); D1 heeft de bredere steek van 10,16 mm. Niet verwisselen.",
                    "K van D1 aan de rechterkant, K van D2 rechts, K van D4 links; volg de silkscreen",
                ),
                (
                    "3",
                    "U2, Q2",
                    "TO-92: platte kant volgens de omtrek. U2 MCP100 pin 1 (vierkante pad, EN) links. Q2 BC557B: pinnen C-B-E vanaf de vierkante pad. U2 en Q2 niet verwisselen (zelfde behuizing).",
                    "Controleer de opdruk na het solderen",
                ),
                (
                    "4",
                    "C2",
                    "1 µF, geen polariteit (tantaal: + naar de vierkante pad).",
                    "",
                ),
                (
                    "5",
                    "J1, J2",
                    "RJ12-bussen: plat op de print drukken, de twee bevestigingspennen en zes contacten solderen.",
                    "",
                ),
                (
                    "6",
                    "Voetjes voor U1",
                    "Twee female headers 1x8 voor de LOLIN: soldeer eerst één pin van elk, controleer de uitlijning met de LOLIN erin, daarna de rest.",
                    "Pin 1 (vierkant) linksonder, USB-C-kant aan de linkerrand",
                ),
                (
                    "7",
                    "Q1 (BD140-16)",
                    "TO-126 staand, vlakke/bedrukte kant naar de omtrek in de silkscreen, pinnen E-C-B vanaf de vierkante pad.",
                    "Niet verwarren met een BD139 (NPN)",
                ),
                (
                    "8",
                    "U3 (MCP1825S)",
                    "TO-220 staand; pin 1 (VIN) op de vierkante pad, metalen tab zoals in de omtrek. Ongeveer 16 mm hoog.",
                    "Geen koelplaat nodig",
                ),
                (
                    "9",
                    "C1",
                    "Liggend: buig de pootjes 90° dicht bij het lichaam (ca. 2,5 mm), + naar de <b>vierkante pad</b>; de streep met het minteken zit aan de andere kant. Lichaam langs de print naar de onderrand.",
                    "Ruimte voor 18 × 35,5 mm; eventueel vastzetten met een druppel siliconenlijm",
                ),
                (
                    "10",
                    "U1 (LOLIN)",
                    "Steek de LOLIN C3 Mini in de voetjes met de <b>USB-C-connector aan de linkerrand</b>. Doe dit na de tests van hoofdstuk 8 (stap B).",
                    "",
                ),
            ],
            ("Stap", "Onderdelen", "Hoe", "Opmerking"),
        )
    }
<p><b>Controle na het solderen:</b> bekijk alle soldeerpunten (glanzende kegels, geen bruggen). Meet met een multimeter (spanningsloos): 3V3 naar GND ≥ 1 kΩ, B naar GND (C1 laadt, oplopend), VBUS naar GND open,
P1_5V naar A (D1 in doorlaat ≈ 0,3 V), REQ naar A (D4) en REQ naar VBUS (D2) diodegedrag, R1 = 3,3 Ω tussen A en E, R2 = 560 Ω tussen BASE en GND.</p>

<h2>{t["h"][7]}</h2>
{
        tbl(
            [
                (
                    "A",
                    "Zonder LOLIN, labvoeding 5,0 V (limiet 250 mA) op J1 pin 1 (+) en pin 3 (−), RJ12-stekker of meetpennen.",
                    "Stroom < 5 mA nadat C1 geladen is; B ≈ 4,5-4,9 V; 3V3 = 3,2-3,4 V; REQ ≈ 4,6-4,9 V onbelast (≥ 4,2 V met een belasting van 5-10 mA); tijdens het laden van C1 is de stroom 160-230 mA, nooit boven 250 mA.",
                ),
                (
                    "B",
                    "Steek de LOLIN erin, voeding zoals bij A.",
                    "ESP start na ongeveer 0,3 s; de statusled brandt; gemiddelde voedingsstroom 40-70 mA, pieken via C1; 3V3 nooit onder 3,2 V (oscilloscoop of een log van 1 s).",
                ),
                (
                    "C",
                    "Haal de voeding weg; sluit alleen USB-C aan (USB-stroommeter ertussen).",
                    "ESP start; piekstroom USB bij het inpluggen < 0,5 A (noteer de piek en de duur); REQ ≈ 4,5-4,9 V; B eindigt op ongeveer 2,7 V.",
                ),
                (
                    "D",
                    "USB aangesloten, sluit daarna de labvoeding aan, haal USB eruit, en andersom.",
                    "Geen reset van de ESP, geen opwarming, geen stroom boven 250 mA uit de voeding.",
                ),
                (
                    "E",
                    "Echte meter op J1 (en een tweede apparaat op J2 indien beschikbaar).",
                    "Telegram elke seconde (DSMR 5) of 10 s (DSMR 4) ontvangen; meterstroom < 250 mA; geen meteralarm.",
                ),
                (
                    "F",
                    "Meet en noteer: VB-minimum tijdens een WiFi-piek, 3V3-minimum, USB-piek, temperatuur van U3 na 10 minuten.",
                    "Vergelijk met hoofdstuk 4: VB ≥ 3,5 V, 3V3 ≥ 3,2 V, U3 minder dan 40 K boven de omgeving.",
                ),
            ],
            ("Test", "Handeling", "Verwacht"),
        )
    }
<p>Als een test mislukt: direct uitschakelen, zoek naar bruggen en verkeerde polariteit (diodes, C1, stand van Q1/Q2) en zie hoofdstuk 9.</p>

<h2>{t["h"][8]}</h2>
<ul>
<li>Opstartpiek bij USB-only: het model is verankerd aan de datasheet van de ME6211C33 (500 mA max, 70 mA kortsluiting), maar de foldback-curve is niet gepubliceerd; <b>meet test C</b>.</li>
<li>DSMR 4.2.2-meters leveren slechts 100 mA (de opstart trekt 160-230 mA gedurende 0,2-0,3 s); de marge van het Data Request-niveau is in het slechtste geval maar 0,1-0,2 V.</li>
<li>D3 telt ongeveer 0,3 V op bij het lage datasignaal; bij het door de norm toegestane maximum (1,0 V) is de ESP32-C3-ingang (0,83 V) niet gegarandeerd laag. Typische meters (0,2 V) zijn geen probleem.</li>
<li>Q1 wordt te heet bij een blijvende kortsluiting op B (zelfde als v3.0). WiFi met 802.11b op 1 Mbit/s en veel herhalingen kan de ESP resetten (de firmware schakelt 802.11b uit).</li>
<li>De behuizing moet ongeveer 18 mm hoog zijn (liggende C1) en een venster of lichtgeleider boven de led van de LOLIN hebben.</li>
</ul>

<h2>{t["h"][9]}</h2>
<ul>
<li>DSMR P1 Companion Standard 5.0.2 (Netbeheer Nederland, 2016) en 4.2.2 (2014).</li>
<li>Microchip MCP1825/MCP1825S-datasheet (DS22056B); Microchip MCP100/101 (DS11187F); Micro One ME6211-datasheet V30; schema van de LOLIN C3 Mini v2.1.0.</li>
<li>Bestanden in de repository: <code>hardware/pcb</code>, <code>hardware/gerbers</code>, <code>hardware/bom</code>, <code>hardware/sim</code>, <code>hardware/docs/verification.md</code>, <code>firmware/sm-esp32c3</code>.</li>
</ul>

<div class="land"><h2>Bijlage A Totaalschema</h2>
<p>De vijf deelschema's uit hoofdstuk 3 aan elkaar gekoppeld in één tekening: elke netnaam uit de deelschema's is hier een draad (A, E, BASE, B, 3V3, EN, RX, DATA, REQ, VBUS, GND).</p>
<div class="fig">{total_schematic(T['nl']['sch']).render()}<div class="cap">Figuur A1 - Totaalschema van de SmartMeter v3.1.1.</div></div></div>
"""


CSS = """
@page { size: A4; margin: 16mm 14mm 16mm 14mm; }
@page land { size: A4 landscape; margin: 12mm 12mm; }
.land { page: land; page-break-before: always; page-break-after: always; }
body { font-family: 'DejaVu Sans', Arial, sans-serif; font-size: 9.6pt; line-height: 1.38; color: #1c1c1c; }
h1 { font-size: 21pt; margin: 0 0 4px 0; color: #17375e; }
.sub { font-size: 11pt; color: #3d5a80; margin-bottom: 2px; }
.ver { font-size: 9pt; color: #666; margin-bottom: 10px; border-bottom: 2px solid #17375e; padding-bottom: 8px; }
h2 { font-size: 13.5pt; color: #17375e; margin: 16px 0 6px 0; border-bottom: 1px solid #b8c4d6; padding-bottom: 2px; page-break-after: avoid; }
h3 { font-size: 10.5pt; margin: 10px 0 4px 0; color: #3d5a80; }
table { border-collapse: collapse; width: 100%; margin: 6px 0 8px 0; font-size: 8.4pt; page-break-inside: auto; }
th { background: #e8eef7; text-align: left; padding: 3px 5px; border: 1px solid #b8c4d6; }
td { padding: 3px 5px; border: 1px solid #c9d2df; vertical-align: top; }
tr { page-break-inside: avoid; }
table.bom { font-size: 7.8pt; }
code { font-family: 'DejaVu Sans Mono', monospace; font-size: 8.2pt; background: #f1f3f6; padding: 0 2px; }
.fig { margin: 8px 0; text-align: center; page-break-inside: avoid; }
.fig img { max-width: 100%; }
.cap { font-size: 8.4pt; color: #555; margin-top: 3px; }
.figs { display: flex; gap: 10px; page-break-inside: avoid; }
.figs .fig { flex: 1; }
ul { margin: 4px 0 6px 0; padding-left: 18px; }
li { margin-bottom: 3px; }
.toc { columns: 2; font-size: 9pt; margin: 6px 0 4px 0; }
"""


def page(lang):
    t = T[lang]
    toc = "".join(f"<div>{html.escape(x)}</div>" for x in t["h"])
    body = body_en() if lang == "en" else body_nl()
    return (
        f'<!doctype html><html lang="{lang}"><head><meta charset="utf-8"><title>{html.escape(t["title"])}</title><style>{CSS}</style></head><body>'
        f'<h1>{html.escape(t["title"])}</h1><div class="sub">{html.escape(t["sub"])}</div><div class="ver">{html.escape(t["ver"])}</div>'
        f'<h3>{t["toc_h"]}</h3><div class="toc">{toc}</div>{body}</body></html>'
    )


def chrome():
    if os.environ.get("CHROME"):
        return os.environ["CHROME"]
    c = glob.glob(
        os.path.expanduser(
            "~/.cache/ms-playwright/chromium_headless_shell-*/chrome-headless-shell-linux64/chrome-headless-shell"
        )
    )
    if not c:
        raise SystemExit("no headless Chromium found; set CHROME")
    return sorted(c)[-1]


if __name__ == "__main__":
    write_bom_csv()
    for lang in ("en", "nl"):
        src = f"/tmp/smartmeter-v3.1.1-hardware-{lang}.html"
        out = os.path.join(DOCS, f"smartmeter-v3.1.1-hardware-{lang}.pdf")
        open(src, "w").write(page(lang))
        subprocess.run(
            [
                chrome(),
                "--no-sandbox",
                "--no-pdf-header-footer",
                f"--print-to-pdf={out}",
                f"file://{src}",
            ],
            check=True,
            capture_output=True,
        )
        print("wrote", out)
