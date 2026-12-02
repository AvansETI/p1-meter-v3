"""Schematic of the P1 kit v3 (ESP32-C3), drawn with schemdraw on fixed coordinates."""
import sys

import schemdraw
import schemdraw.elements as elm

out = sys.argv[1]
schemdraw.config(fontsize=11, lw=1.3, font="DejaVu Sans")
NET = "#047563"


def W(d, *pts, color=None):
    for a, b in zip(pts, pts[1:]):
        line = elm.Line().endpoints(a, b)
        if color:
            line = line.color(color)
        d += line


def dot(d, p):
    d += elm.Dot().at(p)


def net(d, p, text, loc="top"):
    d += elm.Label().at(p).label(text, loc=loc, color=NET, fontsize=11)


with schemdraw.Drawing(file=out, show=False) as d:
    # ---------------- J1 meter connector ----------------
    pins = [("1  +5V", "P1"), ("2  Data Request", "P2"), ("3  Data GND", "P3"), ("4  n.c.", "P4"), ("5  Data", "P5"), ("6  Power GND", "P6")]
    j1 = elm.Ic(
        pins=[elm.IcPin(name=n, side="right", slot=f"{6 - i}/6", anchorname=a) for i, (n, a) in enumerate(pins)],
        size=(3.6, 7.2),
        pinspacing=1.2,
    ).theta(0).anchor("P1").at((0, 0))
    d += j1
    P = {a: (j1.absanchors[a][0], j1.absanchors[a][1]) for _, a in pins}
    d += elm.Label().at((P["P1"][0] - 1.2, P["P1"][1] + 1.0)).label("J1  RJ12 – slimme meter (P1)", fontsize=11)
    x0 = P["P1"][0]
    yA = 0.0  # power row
    yB = P["P4"][1]  # node B row (between pin 4 and 5)
    yData = -19.0
    yD2 = yB - 4.2  # D2 return row (below C1)

    # ---------------- power path ----------------
    xD1a, xD1k = x0 + 1.0, x0 + 3.4
    xA = x0 + 4.4
    W(d, P["P1"], (xD1a, yA))
    dot(d, (x0 + 0.6, yA))
    net(d, (x0 + 0.6, yA + 0.15), "P1_5V")
    d += elm.Schottky().endpoints((xD1a, yA), (xD1k, yA)).label("D1\n1N5817", loc="top", fontsize=10)
    W(d, (xD1k, yA), (xA, yA))
    dot(d, (xA, yA))
    net(d, (xA - 0.3, yA + 0.15), "A")
    xR1a, xR1b = xA + 1.6, xA + 4.0
    W(d, (xA, yA), (xR1a, yA))
    d += elm.Resistor().endpoints((xR1a, yA), (xR1b, yA)).label("R1\n3,3 Ω  0,6 W", loc="bottom", fontsize=10)

    # Q1 BD140 in the power row: emitter left (E), collector right (B), base up.
    xE = xR1b + 0.6
    xq1 = xE + 1.3
    q1 = elm.BjtPnp(circle=True).theta(-90).flip().at((xq1, yA + 0.75)).label("Q1  BD140-16", loc="bottom", ofst=(0, -0.45), fontsize=10)
    d += q1
    q1e, q1c, q1b = (tuple(q1.absanchors[k]) for k in ("emitter", "collector", "base"))
    W(d, (xR1b, yA), q1e)
    dot(d, (xE, yA))
    net(d, (xE, yA - 0.75), "E")

    # Q2 BC557B above: emitter left (A), collector right, base down to E.
    q2 = elm.BjtPnp(circle=True).theta(90).at((xE, yA + 1.8)).label("Q2  BC557B", loc="top", ofst=(0, 0.35), fontsize=10)
    d += q2
    q2e, q2c, q2b = (tuple(q2.absanchors[k]) for k in ("emitter", "collector", "base"))
    W(d, q2b, (xE, yA))
    W(d, q2e, (xA, q2e[1]), (xA, yA))
    W(d, q2c, (xq1, q2c[1]), q1b)
    yR2 = (q2c[1] + q1b[1]) / 2
    dot(d, (xq1, yR2))
    d += elm.Resistor().endpoints((xq1, yR2), (xq1 + 2.4, yR2)).label("R2  560 Ω", loc="top", fontsize=10)
    d += elm.Ground().at((xq1 + 2.4, yR2))
    xBase = xq1 + 1.2

    # Node B row.
    xB = q1c[0] + 0.6
    W(d, q1c, (xB, yA), (xB, yB))
    dot(d, (xB, yB))
    net(d, (xB + 0.45, yB + 0.1), "B")
    xC1 = xBase + 3.6
    W(d, (xB, yB), (xC1, yB))
    dot(d, (xC1, yB))
    d += elm.Capacitor(polar=True).endpoints((xC1, yB), (xC1, yB - 2.4)).label("C1\n10 000 µF\n10 V low-ESR", loc="bottom", fontsize=10)
    d += elm.Ground().at((xC1, yB - 2.4))

    # D2 from the USB/VBUS net (LOLIN 5V pin) to A (cathode at A): Data Request on USB power.
    xD2k, xD2a = xA + 1.2, xA + 3.6
    W(d, (xA, yA), (xA, yD2), (xD2k, yD2))
    d += elm.Schottky().endpoints((xD2a, yD2), (xD2k, yD2)).label("D2\nBAT85", loc="top", fontsize=10)

    # Data Request from A.
    W(d, P["P2"], (xA, P["P2"][1]))
    dot(d, (xA, P["P2"][1]))
    # J1 grounds.
    for a in ("P3", "P6"):
        W(d, P[a], (x0 + 0.8, P[a][1]))
        d += elm.Ground().at((x0 + 0.8, P[a][1]))

    # ---------------- U1 LOLIN C3 Mini ----------------
    xU1 = xC1 + 7.4
    u1 = elm.Ic(
        pins=[
            elm.IcPin(name="VBUS", side="left", slot="3/3", anchorname="VBUS"),
            elm.IcPin(name="GND", side="left", slot="1/3", anchorname="GND"),
            elm.IcPin(name="3V3", side="right", slot="3/3", anchorname="V33"),
            elm.IcPin(name="EN", side="right", slot="1/3", anchorname="EN"),
            elm.IcPin(name="IO10", side="right", slot="2/3", anchorname="IO10"),
            elm.IcPin(name="IO3", side="bottom", slot="1/3", anchorname="IO3"),
            elm.IcPin(name="IO1", side="bottom", slot="2/3", anchorname="IO1"),
            elm.IcPin(name="IO0", side="bottom", slot="3/3", anchorname="IO0"),
        ],
        size=(5.8, 5.6),
        pinspacing=1.9,
        label="U1\nLOLIN C3 Mini v2.1\nESP32-C3FH4\nvoeding via 3V3-pin\n(ME6211 alleen bij USB)\nWS2812B op IO7, knoppen RST, IO9",
        lblsize=9.5,
    ).theta(0).anchor("VBUS").at((xU1, yB))
    d += u1
    U = {k: tuple(u1.absanchors[k]) for k in ("VBUS", "GND", "V33", "EN", "IO10", "IO3", "IO1", "IO0")}
    # VBUS (USB, LOLIN 5V pin) only feeds D2; C1 is NOT on VBUS.
    xVb = xU1 - 1.5
    W(d, (xD2a, yD2), (xVb, yD2), (xVb, yB), U["VBUS"])
    net(d, (xVb - 0.15, yD2 + 0.2), "VBUS", loc="left")
    # U3: low-dropout 3.3 V regulator from C1 (B) to the 3V3 pin.
    u3 = elm.Ic(
        pins=[
            elm.IcPin(name="IN", side="left", slot="1/1", anchorname="VIN"),
            elm.IcPin(name="OUT", side="right", slot="1/1", anchorname="VOUT"),
            elm.IcPin(name="GND", side="bottom", slot="1/1", anchorname="GND"),
        ],
        size=(2.6, 2.2),
    ).theta(0).anchor("VIN").at((xC1 + 1.6, yB))
    d += u3
    W(d, (xC1, yB), (xC1 + 1.6, yB))
    d += elm.Ground().at(tuple(u3.absanchors["GND"]))
    d += elm.Label().at((xC1 + 2.9, yB - 2.9)).label("U3  MCP1825S-3302E/AB\n(TO-220, 3,3 V, 500 mA)", loc="bottom", fontsize=9.5)
    xO = xC1 + 4.6
    yTop = yB + 3.2
    vout = tuple(u3.absanchors["VOUT"])
    W(d, vout, (xO, vout[1]), (xO, yTop), (U["V33"][0] + 0.9, yTop), (U["V33"][0] + 0.9, U["V33"][1]), U["V33"])
    dot(d, (xO + 0.8, yTop))
    d += elm.Capacitor().endpoints((xO + 0.8, yTop), (xO + 0.8, yTop - 2.0)).label("C2\n1 µF", loc="right", fontsize=9.5)
    d += elm.Ground().at((xO + 0.8, yTop - 2.0))
    net(d, (xO + 0.1, yTop + 0.15), "3V3", loc="top")
    W(d, U["GND"], (U["GND"][0] - 0.8, U["GND"][1]))
    d += elm.Ground().at((U["GND"][0] - 0.8, U["GND"][1]))

    # ---------------- RGB status LED (common anode to 3V3) ----------------
    yRail = U["IO3"][1] - 4.6
    for k, (pin, name, colour) in enumerate((("IO3", "R4  100 Ω", "rood"), ("IO1", "R5  100 Ω", "groen"), ("IO0", "R6  100 Ω", "blauw"))):
        px, py = U[pin]
        d += elm.Resistor().endpoints((px, py), (px, py - 2.0)).label(name, loc="bottom", fontsize=9)
        d += elm.LED().endpoints((px, yRail), (px, py - 2.0)).label(colour, loc="bottom", fontsize=9)
    xr0, xr1 = U["IO3"][0], U["IO0"][0]
    W(d, (xr0 - 0.6, yRail), (xr1, yRail))
    for pin in ("IO3", "IO1"):
        dot(d, (U[pin][0], yRail))
    net(d, (xr0 - 0.7, yRail), "3V3", loc="left")
    d += elm.Label().at((xr0 - 0.9, yRail - 0.9)).label("D4  RGB-led 5 mm, gemeenschappelijke anode\nKingbright WP154A4SEJ3VBDZGC/CA (als rev 2.1)", loc="right", fontsize=9)

    # ---------------- U2 supervisor ----------------
    x3 = U["V33"][0] + 2.4
    W(d, U["V33"], (x3 + 2.4, U["V33"][1]))
    net(d, (x3 + 1.2, U["V33"][1] + 0.15), "3V3")
    u2 = elm.Ic(
        pins=[
            elm.IcPin(name="VDD", side="top", slot="1/1", anchorname="VDD"),
            elm.IcPin(name="RST", side="left", slot="1/1", anchorname="RST"),
            elm.IcPin(name="VSS", side="bottom", slot="1/1", anchorname="VSS"),
        ],
        size=(2.6, 2.2),
    ).theta(0).anchor("RST").at((x3 - 1.3, U["EN"][1]))
    d += u2
    d += elm.Label().at((u2.absanchors["VSS"][0], u2.absanchors["VSS"][1] - 1.1)).label("U2  MCP130-300 (of MCP120-300)\n(TO-92)", loc="bottom", fontsize=10)
    vdd = tuple(u2.absanchors["VDD"])
    W(d, (vdd[0], U["V33"][1]), vdd)
    dot(d, (vdd[0], U["V33"][1]))
    rst = tuple(u2.absanchors["RST"])
    W(d, rst, U["EN"])
    vss = tuple(u2.absanchors["VSS"])
    d += elm.Ground().at(vss)

    # ---------------- data line ----------------
    xR3 = x3 + 2.4
    d += elm.Resistor().endpoints((xR3, U["V33"][1]), (xR3, U["IO10"][1])).label("R3\n2,2 kΩ", loc="bottom", fontsize=10)
    W(d, U["IO10"], (xR3, U["IO10"][1]))
    dot(d, (xR3, U["IO10"][1]))
    net(d, (xR3 + 0.6, U["IO10"][1] - 0.1), "RX", loc="right")
    W(d, (xR3, U["IO10"][1]), (xR3, yData))
    xD3a, xD3k = xR3 - 0.6, xR3 - 3.0
    W(d, (xR3, yData), (xD3a, yData))
    d += elm.Schottky().endpoints((xD3a, yData), (xD3k, yData)).label("D3  BAT85", loc="bottom", fontsize=10)
    xDt = x0 + 1.8
    W(d, (xD3k, yData), (xDt, yData), (xDt, P["P5"][1]), P["P5"])
    dot(d, (xDt, P["P5"][1]))
    net(d, (xDt + 0.2, yData + 0.15), "DATA")

    # ---------------- J2 pass-through ----------------
    j2pins = [("1  +5V", "Q1"), ("2  Data Request", "Q2"), ("3  Data GND", "Q3"), ("4  n.c.", "Q4"), ("5  Data", "Q5"), ("6  Power GND", "Q6")]
    j2 = elm.Ic(
        pins=[elm.IcPin(name=n, side="right", slot=f"{6 - i}/6", anchorname=a) for i, (n, a) in enumerate(j2pins)],
        size=(3.6, 7.2),
        pinspacing=1.2,
    ).theta(0).anchor("Q1").at((x0 + 9.0, -10.0))
    d += j2
    Q = {a: tuple(j2.absanchors[a]) for _, a in j2pins}
    d += elm.Label().at((Q["Q1"][0] - 1.2, Q["Q1"][1] + 1.0)).label("J2  RJ12 – doorlus (bijv. laadpaal)", fontsize=11)
    for a, text in (("Q1", "P1_5V"), ("Q2", "A"), ("Q5", "DATA")):
        W(d, Q[a], (Q[a][0] + 1.2, Q[a][1]))
        net(d, (Q[a][0] + 1.25, Q[a][1]), text, loc="right")
    for a in ("Q3", "Q6"):
        W(d, Q[a], (Q[a][0] + 0.8, Q[a][1]))
        d += elm.Ground().at((Q[a][0] + 0.8, Q[a][1]))
    d += elm.Label().at((Q["Q6"][0] - 4.6, Q["Q6"][1] - 1.5)).label(
        "J2 pin 1 = +5V van de meter (doorgelust):\nalleen gebruiken als de ESP op een USB-adapter zit", loc="right", fontsize=9, color="#b03a2e"
    )
