"""Builds the build manual and the installation manual (Dutch and English PDFs) for SmartMeter v3.1.1.

Usage:  python3 build_manual.py [output_dir]     (default: the parent of this directory; needs headless Chromium)

Style and logo come from the web flasher (site/); the screenshots of the kit's web page from screens.py.
"""

import base64
import glob
import math
import os
import subprocess
import sys
import tempfile

LANG = "nl"


def t(nl, en):
    return nl if LANG == "nl" else en


# ------------------------------------------------------------------ SVG helpers
def svg(w, h, body, width="100%"):
    return f'<svg viewBox="0 0 {w} {h}" style="width:{width};height:auto" font-family="DejaVu Sans, sans-serif">{body}</svg>'


def R(x, y, w, h, fill, stroke="none", sw=1, rx=0, extra=""):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}" {extra}/>'


def C(x, y, r, fill, stroke="none", sw=1):
    return f'<circle cx="{x}" cy="{y}" r="{r}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>'


def L(x1, y1, x2, y2, stroke="#222", sw=1, extra=""):
    return f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{stroke}" stroke-width="{sw}" {extra}/>'


def P(d, fill="none", stroke="#222", sw=1, extra=""):
    return (
        f'<path d="{d}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}" {extra}/>'
    )


def T(x, y, s, size=14, fill="#1c1c1c", anchor="middle", bold=False, extra=""):
    w = "bold" if bold else "normal"
    return f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" font-weight="{w}" {extra}>{s}</text>'


def arrow(x1, y1, x2, y2, color="#d9480f", sw=3):
    a = math.atan2(y2 - y1, x2 - x1)
    pts = " ".join(
        f"{x2 - 11 * math.cos(a + d):.1f},{y2 - 11 * math.sin(a + d):.1f}"
        for d in (-0.45, 0.45)
    )
    return (
        L(x1, y1, x2 - 6 * math.cos(a), y2 - 6 * math.sin(a), color, sw)
        + f'<polygon points="{x2},{y2} {pts}" fill="{color}"/>'
    )


METAL = "#b9c0c8"
BODY = "#23262b"
BANDS = {
    "orange": "#f08c00",
    "black": "#111",
    "silver": "#c9ced6",
    "brown": "#7a4a21",
    "green": "#2b8a3e",
    "blue": "#1c63d6",
    "red": "#d62828",
}


# ------------------------------------------------------------------ component drawings (local units)
def resistor(cx, cy, length, bands, h=26, lead=True):
    x = cx - length / 2
    s = L(x - 34, cy, x + length + 34, cy, METAL, 4) if lead else ""
    s += R(
        x,
        cy - h / 2,
        length,
        h,
        "#d8c29a" if not bands else "#8ecae6",
        "#555",
        1.2,
        h / 2.4,
    )
    for i, b in enumerate(bands):
        bx = x + length * (0.14 + 0.14 * i) + (length * 0.08 if i == 4 else 0)
        s += R(bx, cy - h / 2, length * 0.07, h, BANDS[b])
    return s


def diode(cx, cy, length, k_left, h=26, lead=True):
    x = cx - length / 2
    s = L(x - 30, cy, x + length + 30, cy, METAL, 4) if lead else ""
    s += R(x, cy - h / 2, length, h, BODY, "#000", 1, 4)
    s += R(
        x + (length * 0.1 if k_left else length * 0.76),
        cy - h / 2,
        length * 0.14,
        h,
        "#e9ecef",
    )
    return s


def to92(cx, cy, r, label):
    """Top view, flat side down."""
    d = f"M {cx - r} {cy + r * 0.45} A {r} {r} 0 1 1 {cx + r} {cy + r * 0.45} Z"
    return P(d, BODY, "#000") + T(cx, cy, label, r * 0.34, "#fff")


# ------------------------------------------------------------------ board (coordinates from the KiCad file, mm)
S = 12.0
X0, Y0 = 97.536, 29.464


def X(x):
    return round((x - X0) * S + 10, 1)


def Y(y):
    return round((y - Y0) * S + 10, 1)


def pad(x, y, square=False, r=0.8):
    rr = r * S
    s = (
        R(X(x) - rr, Y(y) - rr, 2 * rr, 2 * rr, "#e8c766")
        if square
        else C(X(x), Y(y), rr, "#e8c766")
    )
    return s + C(X(x), Y(y), rr * 0.45, "#333")


PADS = {
    "R1": [(142.16, 40.8), (132.0, 40.8)],
    "R2": [(135.5, 57), (143.12, 57)],
    "R3": [(135.5, 60.2), (143.12, 60.2)],
    "D1": [(142.16, 37.6, 1), (132.0, 37.6)],
    "D2": [(143.12, 53.6, 1), (135.5, 53.6)],
    "D3": [(135.5, 63.4, 1), (143.12, 63.4)],
    "D4": [(134.6, 33, 1), (142.22, 33)],
    "Q1": [(132, 44.6, 1), (134.54, 44.6), (137.08, 44.6)],
    "Q2": [(135.2, 49.2, 1), (137.74, 49.2), (140.28, 49.2)],
    "U2": [(135.5, 67.7, 1), (138.04, 67.7), (140.58, 67.7)],
    "U3": [(136.6, 73.8, 1), (139.14, 73.8), (141.68, 73.8)],
    "C2": [(147, 74.5), (149.5, 74.5)],
    "C1": [(150.45, 31.4, 1), (157.95, 31.4)],
    "HDR": [(107.34 + 2.54 * i, 51.61) for i in range(8)]
    + [(107.34 + 2.54 * i, 74.47, int(i == 0)) for i in range(8)],
    "J1": [(107.95 - 1.27 * i, 46.736 - 2.54 * (i % 2)) for i in range(6)],
    "J2": [(122.55 - 1.27 * i, 46.736 - 2.54 * (i % 2)) for i in range(6)],
}


def silk_box(x1, y1, x2, y2):
    return R(X(x1), Y(y1), (x2 - x1) * S, (y2 - y1) * S, "none", "#fff", 1.5)


def silk(ref):
    w = "#fff"
    if ref in ("R1", "R2", "R3", "D1", "D2", "D3", "D4"):
        (a, b) = PADS[ref]
        x1, x2 = sorted((a[0], b[0]))
        length = 6.3 if ref[0] == "R" else 5.2
        cx = (x1 + x2) / 2
        s = silk_box(cx - length / 2, a[1] - 1.35, cx + length / 2, a[1] + 1.35)
        if ref[0] == "D":
            left = a[0] < b[0]
            bx = cx - length / 2 + 0.9 if left else cx + length / 2 - 0.9
            s += L(X(bx), Y(a[1] - 1.35), X(bx), Y(a[1] + 1.35), w, 4)
            s += T(
                X(a[0] - (1.9 if left else -1.9)), Y(a[1]) + 5, "K", 15, w, bold=True
            )
        else:
            s += T(X(cx), Y(a[1]) + 5, ref, 13, w)
        return s
    if ref in ("Q2", "U2"):
        cx, cy = PADS[ref][1][0], PADS[ref][1][1]
        r = 3.0 * S
        d = f"M {X(cx) - r * 0.8} {Y(cy) + r * 0.6} A {r} {r} 0 1 1 {X(cx) + r * 0.8} {Y(cy) + r * 0.6} Z"
        return P(d, "none", w, 1.5)
    if ref == "Q1":
        return silk_box(130.4, 42.5, 138.7, 46) + L(
            X(130.4), Y(43.1), X(138.7), Y(43.1), w, 1.5
        )
    if ref == "U3":
        return silk_box(134.0, 70.6, 144.3, 75.2) + L(
            X(134.0), Y(72.1), X(144.3), Y(72.1), w, 1.5
        )
    if ref == "C2":
        return silk_box(146.1, 73.1, 150.4, 75.9)
    if ref == "C1":
        return silk_box(145.2, 33.9, 163.2, 69.4) + T(
            X(147.9), Y(31.9), "+", 30, w, bold=True
        )
    if ref == "HDR":
        return silk_box(99.1, 50.2, 133.3, 75.8) + T(
            X(101.4),
            Y(63),
            "USB",
            15,
            w,
            extra=f'transform="rotate(-90 {X(101.4)} {Y(63)})"',
        )
    if ref == "J1":
        return silk_box(98.0, 36.3, 111.4, 48.1) + T(
            X(104.7), Y(49.6), "J1 METER", 12, w
        )
    if ref == "J2":
        return silk_box(112.6, 36.3, 126.1, 48.1) + T(
            X(119.3), Y(49.6), "J2 DOORLUS", 12, w
        )
    return ""


def part(ref):
    """Mounted component, top view, in board coordinates."""
    if ref in ("R1", "R2", "R3"):
        a, b = PADS[ref]
        bands = {
            "R1": ["orange", "orange", "black", "silver", "brown"],
            "R2": ["green", "blue", "black", "black", "brown"],
            "R3": ["red", "red", "black", "brown", "brown"],
        }[ref]
        cx, cy = X((a[0] + b[0]) / 2), Y(a[1])
        return (
            L(X(a[0]), cy, X(b[0]), cy, METAL, 5)
            + resistor(cx, cy, 6.3 * S, bands, 2.4 * S, False)
            + T(cx, cy + 5, ref, 13, "#fff", bold=True, extra='stroke="#000" stroke-width="3" paint-order="stroke"')
        )
    if ref[0] == "D":
        a, b = PADS[ref]
        cx, cy = X((a[0] + b[0]) / 2), Y(a[1])
        return (
            L(X(a[0]), cy, X(b[0]), cy, METAL, 6)
            + diode(cx, cy, 5.2 * S, a[0] < b[0], 2.6 * S, False)
            + T(cx, cy + 5, ref, 13, "#ffd43b", bold=True)
        )
    if ref in ("Q2", "U2"):
        p = PADS[ref][1]
        return to92(
            X(p[0]), Y(p[1]), 2.9 * S, "BC557" if ref == "Q2" else "MCP100"
        ) + T(X(p[0]) + 47, Y(p[1]), ref, 13, "#fff", bold=True)
    if ref == "Q1":
        return (
            R(X(130.5), Y(43.0), 8.1 * S, 2.9 * S, BODY)
            + R(X(130.5), Y(42.6), 8.1 * S, 0.6 * S, METAL)
            + T(X(134.54), Y(45.2), "BD140", 15, "#fff")
            + T(X(140.6), Y(45), "Q1", 13, "#fff", bold=True)
        )
    if ref == "U3":
        return (
            R(X(134.1), Y(72.1), 10.1 * S, 3.0 * S, BODY)
            + R(X(134.1), Y(70.9), 10.1 * S, 1.2 * S, METAL, "#666")
            + T(X(139.14), Y(74.2), "MCP1825S", 15, "#fff")
            + T(X(139.14), Y(70.2), "U3", 13, "#fff", bold=True)
        )
    if ref == "C2":
        return (
            L(X(147), Y(74.5), X(149.5), Y(74.5), METAL, 5)
            + R(X(146.3), Y(73.4), 3.9 * S, 2.3 * S, "#e0a100", "#8a6200", 1, 8)
            + T(X(148.25), Y(74.9), "105", 13)
            + T(X(152), Y(75), "C2", 13, "#fff", bold=True)
        )
    if ref == "C1":
        s = "".join(
            P(f"M {X(x)} {Y(31.4)} L {X(x)} {Y(34.6)}", "none", METAL, 7)
            for x in (150.45, 157.95)
        )
        s += R(X(145.3), Y(34.0), 17.8 * S, 35.3 * S, "#1d3557", "#000", 1.5, 14)
        s += R(X(158.6), Y(34.0), 3.2 * S, 35.3 * S, "#ced4da")
        s += "".join(
            T(X(160.2), Y(y), "−", 30, "#111", bold=True) for y in (41, 51, 61)
        )
        s += (
            T(X(151.8), Y(51), "C1", 24, "#fff", bold=True)
            + T(X(151.8), Y(54), "10000 µF", 17, "#fff")
            + T(X(151.8), Y(56.6), "10 V", 17, "#fff")
        )
        return s
    if ref == "HDR":
        s = ""
        for y in (51.61, 74.47):
            s += R(X(106.07), Y(y - 1.27), 20.32 * S, 2.54 * S, BODY, "#000", 1, 3)
            s += "".join(
                R(X(107.34 + 2.54 * i) - 6, Y(y) - 6, 12, 12, "#c9a227")
                for i in range(8)
            )
        return s
    if ref in ("J1", "J2"):
        x1, x2 = (98.1, 111.3) if ref == "J1" else (112.7, 126.0)
        s = R(X(x1), Y(30.9), (x2 - x1) * S, 17.1 * S, "#2f3338", "#000", 1.5, 6)
        s += R(X(x1 + 3), Y(30.9), (x2 - x1 - 6) * S, 4 * S, "#111")
        return (
            s
            + T(X((x1 + x2) / 2), Y(42), "RJ12", 18, "#fff")
            + T(X((x1 + x2) / 2), Y(45), ref, 18, "#fff", bold=True)
        )
    return ""


ORDER = [
    "R1",
    "R2",
    "R3",
    "D3",
    "D1",
    "D2",
    "D4",
    "U2",
    "Q2",
    "C2",
    "HDR",
    "J1",
    "J2",
    "Q1",
    "U3",
    "C1",
]
ALL = list(ORDER)


def board(done=(), new=(), width="100%", marks=""):
    w, h = round(66.294 * S + 20), round(47.244 * S + 20)
    b = R(10, 10, w - 20, h - 20, "#1f6f4a", "#0b3d28", 3, 8)
    for x, y in ((129.794, 33.02), (160.147, 72.898), (101.219, 73.025)):
        b += C(X(x), Y(y), 3 * S, "#e8c766") + C(X(x), Y(y), 1.6 * S, "#fff")
    for ref in ALL:
        b += silk(ref) + "".join(
            pad(p[0], p[1], len(p) > 2 and p[2]) for p in PADS[ref]
        )
    for ref in ALL:
        if ref in done and ref not in new:
            b += f'<g opacity="0.55">{part(ref)}</g>'
    for ref in ALL:
        if ref in new:
            b += part(ref)
            xs = [p[0] for p in PADS[ref]]
            ys = [p[1] for p in PADS[ref]]
            box = (min(xs) - 1.8, min(ys) - 2, max(xs) + 1.8, max(ys) + 2)
            if ref == "C1":
                box = (144.6, 29.9, 163.6, 70)
            if ref in ("J1", "J2"):
                box = (min(xs) - 3.2, 30.2, max(xs) + 3.2, 48.6)
            b += R(
                X(box[0]),
                Y(box[1]),
                (box[2] - box[0]) * S,
                (box[3] - box[1]) * S,
                "none",
                "#ffd43b",
                4,
                8,
                'stroke-dasharray="10 6"',
            )
    return svg(w, h, b + marks, width)


# ------------------------------------------------------------------ component portraits (260 x 180)
def card(name, drawing, text):
    return f'<div class="card">{svg(260, 180, drawing)}<b>{name}</b><br>{text}</div>'


def legs(xs, y1, y2):
    return "".join(R(x - 3, y1, 6, y2 - y1, METAL, "#777", 0.5) for x in xs)


def p_res(bands):
    return resistor(130, 90, 130, bands, 46) + "".join(
        T(
            130 - 65 + 130 * (0.175 + 0.14 * i) + (10.4 if i == 4 else 0),
            135,
            str(i + 1),
            13,
        )
        for i in range(5)
    )


def p_diode():
    return (
        diode(130, 90, 130, False, 48)
        + T(130, 95, "1N5817", 15, "#fff")
        + arrow(190, 35, 171, 62)
        + T(190, 28, t("streep = K", "stripe = K"), 15, "#d9480f", bold=True)
    )


def p_to92(l1, l2, pins):
    s = (
        legs((100, 130, 160), 105, 160)
        + R(75, 35, 110, 80, BODY, "#000", 1, 10)
        + T(130, 70, l1, 17, "#fff")
        + T(130, 95, l2, 15, "#fff")
    )
    return s + "".join(
        T(x, 176, p, 14, bold=True) for x, p in zip((100, 130, 160), pins)
    )


def p_bd140():
    s = (
        legs((95, 130, 165), 118, 160)
        + R(65, 20, 130, 100, BODY, "#000", 1, 6)
        + C(130, 45, 13, "#eee", METAL, 4)
    )
    s += T(130, 85, "BD140-16", 17, "#fff") + T(130, 106, "ST", 12, "#fff")
    return s + "".join(
        T(x, 176, p, 14, bold=True) for x, p in zip((95, 130, 165), "ECB")
    )


def p_reg():
    s = (
        legs((95, 130, 165), 125, 162)
        + R(70, 8, 120, 55, METAL, "#666")
        + C(130, 32, 13, "#fff", "#666", 2)
        + R(70, 55, 120, 72, BODY)
    )
    s += T(130, 85, "MCP1825S", 16, "#fff") + T(130, 108, "3302E", 14, "#fff")
    return s + "".join(
        T(x, 176, p, 12, bold=True)
        for x, p in zip((88, 130, 174), ("IN", "GND", "OUT"))
    )


def p_cer():
    return (
        legs((112, 148), 100, 165)
        + R(85, 45, 90, 70, "#e0a100", "#8a6200", 2, 30)
        + T(130, 87, "105", 22, bold=True)
    )


def p_elco():
    s = (
        legs((105,), 140, 178)
        + legs((155,), 140, 163)
        + R(80, 8, 100, 138, "#1d3557", "#000", 1, 12)
        + R(145, 8, 27, 138, "#ced4da")
    )
    s += "".join(T(158, y, "−", 24, bold=True) for y in (45, 85, 125))
    s += (
        T(112, 65, "10000", 15, "#fff")
        + T(112, 85, "µF", 15, "#fff")
        + T(112, 108, "10V", 15, "#fff")
    )
    return (
        s
        + T(80, 174, t("lang = +", "long = +"), 13, "#d9480f", bold=True)
        + T(205, 165, t("kort = −", "short = −"), 13, "#d9480f", bold=True)
    )


def p_rj12():
    s = legs([90 + 16 * i for i in range(6)], 140, 165) + R(
        55, 30, 150, 115, "#2f3338", "#000", 2, 8
    )
    s += P("M 90 55 H 170 V 105 H 150 V 120 H 110 V 105 H 90 Z", "#0b0c0e", "#555", 2)
    return s + "".join(
        L(105 + 10 * i, 55, 105 + 10 * i, 75, "#c9a227", 3) for i in range(6)
    )


def p_header(female):
    s = ""
    if female:
        s += legs([45 + 24 * i for i in range(8)], 110, 150) + R(32, 55, 194, 58, BODY)
        s += "".join(R(39 + 24 * i, 62, 12, 12, "#c9a227") for i in range(8))
    else:
        s += legs([45 + 24 * i for i in range(8)], 35, 150) + R(32, 98, 194, 20, BODY)
    return s


def lolin(x, y, k=1.0, pins_filled=True, labels=True):
    """Top view of the LOLIN C3 Mini, USB-C on the left; 240 x 178 units."""
    s = R(0, 0, 240, 178, "#15406b", "#0a2540", 2, 10)
    s += R(-8, 62, 50, 54, METAL, "#555", 2, 8) + T(17, 93, "USB-C", 10)
    for i in range(8):
        for py in (10, 168):
            s += C(54 + 24 * i, py, 7, "#e8c766") + (
                C(54 + 24 * i, py, 3, "#666")
                if pins_filled
                else C(54 + 24 * i, py, 3, "#fff")
            )
    s += (
        R(52, 30, 24, 22, "#ddd", "#333")
        + C(64, 41, 6, "#222")
        + R(52, 126, 24, 22, "#ddd", "#333")
        + C(64, 137, 6, "#222")
    )
    s += R(92, 124, 24, 24, "#fff", "#999") + C(104, 136, 7, "#ffd43b")
    s += (
        R(106, 56, 66, 66, BODY)
        + T(139, 87, "ESP32", 13, "#fff")
        + T(139, 105, "-C3", 13, "#fff")
    )
    s += R(196, 40, 30, 98, "#c0392b")
    if labels:
        s += (
            T(86, 45, "RST", 12, "#fff", "start")
            + T(80, 119, "9", 14, "#fff", "start")
            + T(120, 164 - 6, "LED", 11, "#fff", "start")
        )
    return f'<g transform="translate({x} {y}) scale({k})">{s}</g>'


def p_pcb():
    return (
        R(45, 30, 170, 121, "#1f6f4a", "#0b3d28", 3, 6)
        + C(130, 47, 8, "#e8c766")
        + C(60, 138, 8, "#e8c766")
        + C(200, 138, 8, "#e8c766")
        + T(130, 95, "SmartMeter", 16, "#fff")
        + T(130, 118, "v3.1.1", 16, "#fff")
    )


def p_cable():
    s = P("M 55 90 C 100 20, 160 160, 205 90", "none", "#333", 10)
    for x in (22, 200):
        s += R(x, 70, 40, 40, "#cfe3ee", "#557", 2, 4) + "".join(
            L(x + 8 + 5 * i, 72, x + 8 + 5 * i, 86, "#c9a227", 2) for i in range(6)
        )
    return s


# ------------------------------------------------------------------ soldering drawings
def joint_scene(iron, tin, cone):
    s = (
        R(10, 130, 220, 16, "#1f6f4a")
        + R(70, 124, 45, 6, "#e8c766")
        + R(135, 124, 45, 6, "#e8c766")
        + R(121, 40, 8, 125, METAL)
    )
    if cone:
        s += P(
            "M 70 124 Q 118 112 121 80 L 129 80 Q 132 112 180 124 Z",
            "#aab2bb",
            "#667",
            1.5,
        )
    if iron:
        s += P("M 8 55 L 34 40 L 117 112 L 112 124 Z", "#c77b30", "#7a4a21", 1.5) + P(
            "M 0 28 L 24 12 L 36 40 L 10 56 Z", "#333"
        )
    if tin:
        s += L(240, 40, 133, 112, "#8d99a6", 7) + arrow(215, 45, 165, 79, sw=2)
    return svg(240, 165, s)


def fig_quality():
    def one(x, kind, label, color):
        s = (
            R(x, 100, 150, 14, "#1f6f4a")
            + R(x + 40, 94, 70, 6, "#e8c766")
            + R(x + 71, 30, 8, 100, METAL)
        )
        if kind == "good":
            s += P(
                f"M {x + 40} 94 Q {x + 69} 86 {x + 71} 56 L {x + 79} 56 Q {x + 81} 86 {x + 110} 94 Z",
                "#aab2bb",
                "#667",
            )
        elif kind == "ball":
            s += C(x + 75, 66, 22, "#aab2bb", "#667")
        elif kind == "dry":
            s += P(
                f"M {x + 79} 94 Q {x + 115} 92 {x + 105} 76 Q {x + 95} 62 {x + 79} 68 Z",
                "#aab2bb",
                "#667",
            )
        else:
            s += P(
                f"M {x + 25} 94 Q {x + 45} 60 {x + 75} 76 Q {x + 112} 56 {x + 130} 94 Z",
                "#aab2bb",
                "#667",
            ) + R(x + 118, 30, 8, 100, METAL)
        return s + T(
            x + 75,
            135,
            ("✔ " if kind == "good" else "✘ ") + label,
            15,
            color,
            bold=True,
        )

    return svg(
        800,
        145,
        '<g transform="translate(30 0)">' +
        one(0, "good", t("goed: glanzende kegel", "good: shiny cone"), "#2b8a3e")
        + one(200, "ball", t("bol: pad te koud", "ball: pad too cold"), "#c92a2a")
        + one(400, "dry", t("half: te weinig", "half: not enough"), "#c92a2a")
        + one(600, "bridge", t("brug: te veel", "bridge: too much"), "#c92a2a") + "</g>",
    )


def fig_bend():
    s = resistor(110, 40, 90, ["red", "red", "black", "brown", "brown"], 26)
    s += T(110, 90, t("1. recht uit de zak", "1. straight from the bag"), 13)
    s += P("M 292 80 V 40 H 408 V 80", "none", METAL, 5) + resistor(
        350, 40, 76, ["red", "red", "black", "brown", "brown"], 24, False
    )
    s += T(
        350,
        105,
        t("2. buig 90° op gaatjesafstand", "2. bend 90° to the hole pitch"),
        13,
    )
    s += (
        R(500, 62, 180, 14, "#1f6f4a")
        + P("M 560 78 L 545 105 M 625 78 L 640 105", "none", METAL, 5)
        + P("M 560 78 V 45 H 625 V 78", "none", METAL, 5)
    )
    s += resistor(592, 45, 44, [], 20, False) + T(
        592,
        130,
        t(
            "3. door de print, pootjes iets spreiden",
            "3. through the board, splay legs",
        ),
        13,
    )
    return svg(720, 140, s)


def fig_cut():
    s = R(20, 90, 260, 14, "#1f6f4a")
    for x in (90, 210):
        s += R(x - 4, 20, 8, 100, METAL) + P(
            f"M {x - 28} 90 Q {x - 5} 82 {x - 4} 62 L {x + 4} 62 Q {x + 5} 82 {x + 28} 90 Z",
            "#aab2bb",
            "#667",
        )
        s += L(x - 30, 58, x + 30, 58, "#d9480f", 3, 'stroke-dasharray="6 4"')
    s += T(150, 40, t("knip hier", "cut here"), 14, "#d9480f", bold=True)
    return svg(300, 130, s, "55%")


def fig_header_lolin():
    s = R(20, 200, 560, 22, "#1f6f4a") + T(
        300, 240, t("hoofdprint (dient als mal)", "main board (used as a jig)"), 14
    )
    s += R(130, 150, 340, 50, BODY) + T(
        300,
        193,
        t("female header (al gesoldeerd)", "female header (already soldered)"),
        14,
        "#fff",
    )
    xs = [150 + 43 * i for i in range(8)]
    s += (
        "".join(R(x - 4, 62, 8, 110, METAL, "#777", 0.5) for x in xs)
        + R(130, 112, 340, 18, "#111")
        + R(110, 92, 380, 20, "#15406b")
    )
    s += R(100, 80, 40, 14, METAL, "#555") + T(75, 91, "USB-C", 13)
    s += "".join(
        P(
            f"M {x - 12} 92 Q {x - 4} 86 {x - 4} 72 L {x + 4} 72 Q {x + 4} 86 {x + 12} 92 Z",
            "#aab2bb",
            "#667",
        )
        for x in xs
    )
    s += arrow(560, 30, 460, 80) + T(
        560, 22, t("hier solderen", "solder here"), 15, "#d9480f", "end", True
    )
    s += T(590, 105, "LOLIN", 14, anchor="end", bold=True) + T(
        70, 68, t("korte kant omhoog", "short end up"), 12, anchor="end"
    )
    s += T(100, 150, t("lange kant omlaag", "long end down"), 12, anchor="end")
    return svg(730, 250, f'<g transform="translate(120 0)">{s}</g>')


def fig_polarity():
    s = (
        diode(110, 55, 90, True, 34)
        + silkmini(110, 130, True)
        + arrow(77, 80, 77, 110)
        + T(
            110,
            175,
            t("diode: streep op streep", "diode: stripe on stripe"),
            15,
            bold=True,
        )
    )
    # TO-92 flat side
    s += (
        to92(340, 55, 36, "BC557")
        + P("M 304 140 A 36 36 0 1 1 376 140 Z", "#1f6f4a", "#000")
        + arrow(340, 76, 340, 100)
        + T(340, 175, t("TO-92: plat op plat", "TO-92: flat on flat"), 15, bold=True)
    )
    s += (
        R(520, 20, 70, 80, "#1d3557", "#000", 1, 8)
        + R(566, 20, 20, 80, "#ced4da")
        + T(576, 65, "−", 24, bold=True)
        + R(510, 125, 100, 40, "#1f6f4a")
        + T(535, 152, "+", 26, "#fff", bold=True)
        + C(535, 120, 6, "#e8c766")
        + T(
            560,
            175,
            t("elco: − weg van de +", "capacitor: − away from +"),
            15,
            bold=True,
        )
    )
    return svg(660, 185, s)


def silkmini(cx, cy, k_left):
    x = cx - 45
    return (
        R(x - 20, cy - 24, 130, 48, "#1f6f4a")
        + R(x, cy - 17, 90, 34, "none", "#fff", 2)
        + L(
            x + (15 if k_left else 75),
            cy - 17,
            x + (15 if k_left else 75),
            cy + 17,
            "#fff",
            7,
        )
    )


def fig_tools():
    def lab(x, y, s):
        return T(x, y, s, 14, bold=True)

    s = (
        R(30, 62, 95, 26, "#1864ab", rx=8)
        + R(125, 68, 40, 14, METAL)
        + P("M 165 70 L 200 75 L 165 80 Z", "#c77b30")
        + lab(115, 120, t("soldeerbout", "soldering iron"))
    )
    s += (
        P("M 255 90 H 335 L 320 60 H 270 Z", "#495057")
        + P("M 270 60 q 10 -30 20 0 q 10 -30 20 0 q 8 -25 15 0", "none", "#868e96", 4)
        + lab(295, 120, t("standaard + spons", "stand + sponge"))
    )
    s += (
        C(430, 65, 33, "#8d99a6", "#555", 3)
        + C(430, 65, 10, "#fff")
        + L(458, 80, 485, 92, "#8d99a6", 5)
        + lab(440, 120, t("soldeer 0,8 mm", "solder 0.8 mm"))
    )
    s += P(
        "M 560 95 L 590 55 L 575 30 M 620 95 L 590 55 L 605 30", "none", "#c92a2a", 9
    ) + lab(590, 120, t("zijkniptang", "side cutter"))
    s += (
        R(45, 145, 90, 110, "#f59f00", "#333", 2, 10)
        + R(57, 158, 66, 32, "#d8f3dc")
        + T(90, 180, "0.00", 16)
        + C(90, 218, 18, "#333")
        + P("M 75 250 q -40 20 -50 -20", "none", "#c92a2a", 4)
        + lab(90, 280, "multimeter")
    )
    s += P("M 255 155 L 300 245 M 285 150 L 305 245", "none", "#868e96", 8) + lab(
        295, 280, t("pincet", "tweezers")
    )
    s += (
        R(390, 180, 90, 40, "#222", rx=6)
        + R(480, 188, 28, 24, METAL)
        + P("M 390 200 q -40 0 -30 40", "none", "#222", 8)
        + lab(435, 280, t("USB-C datakabel", "USB-C data cable"))
    )
    s += (
        R(540, 160, 120, 80, "#adb5bd", "#333", 2, 6)
        + R(550, 170, 100, 60, "#e7f5ff")
        + R(525, 240, 150, 10, "#868e96")
        + lab(600, 280, t("computer", "computer"))
    )
    return svg(690, 295, s)


# ------------------------------------------------------------------ commissioning and app drawings
def fig_connect():
    s = (
        R(15, 30, 170, 180, "#e9ecef", "#495057", 3, 12)
        + R(40, 55, 120, 50, "#d8f3dc", "#333")
        + T(100, 87, "001234 kWh", 16)
        + R(70, 150, 60, 36, "#222")
        + T(100, 140, "P1", 18, bold=True)
        + T(100, 230, t("slimme meter", "smart meter"), 14, bold=True)
    )
    s += (
        R(310, 70, 200, 140, "#1f6f4a", "#0b3d28", 3, 8)
        + R(325, 74, 60, 55, "#2f3338")
        + R(400, 74, 60, 55, "#2f3338")
        + T(355, 106, "J1", 17, "#fff", bold=True)
        + T(430, 106, "J2", 17, "#fff", bold=True)
        + T(410, 180, "SmartMeter", 17, "#fff")
    )
    s += P("M 100 186 C 100 280, 355 0, 355 76", "none", "#333", 7) + T(
        240, 22, t("RJ12-kabel naar J1", "RJ12 cable to J1"), 14, "#d9480f", bold=True
    )
    s += (
        P(
            "M 310 165 H 260 V 255 H 560",
            "none",
            "#1864ab",
            6,
            'stroke-dasharray="10 6"',
        )
        + R(560, 235, 60, 45, "#fff", "#333", 2, 6)
        + T(
            360,
            286,
            t(
                "USB-C-adapter 5 V (als de meter geen stroom geeft)",
                "USB-C 5 V adapter (if the meter gives no power)",
            ),
            13,
        )
    )
    return svg(650, 295, s)


def phone(x, title, rows):
    s = (
        R(x, 5, 180, 330, "#222", rx=24)
        + R(x + 8, 25, 164, 290, "#fff", rx=8)
        + R(x + 8, 25, 164, 34, "#293d66")
        + T(x + 90, 47, title, 12, "#fff", bold=True)
    )
    y = 70
    for kind, text in rows:
        if kind == "btn":
            s += R(x + 20, y, 140, 28, "#d9480f", rx=6) + T(
                x + 90, y + 19, text, 12, "#fff", bold=True
            )
        elif kind == "in":
            s += R(x + 20, y, 140, 28, "#f1f3f5", "#adb5bd", 1, 5) + T(
                x + 27, y + 19, text, 11, "#555", "start"
            )
        elif kind == "big":
            s += T(x + 90, y + 24, text, 24, "#2b8a3e", bold=True)
        elif kind == "bars":
            s += "".join(
                R(x + 22 + 17 * i, y + 80 - h, 12, h, "#1c63d6")
                for i, h in enumerate((25, 40, 30, 62, 75, 48, 35, 55))
            )
            y += 55
        else:
            s += T(x + 90, y + 18, text, 11)
        y += 38
    return s


def fig_wifi():
    s = phone(
        0,
        "Wi-Fi",
        [
            ("txt", t("Netwerken:", "Networks:")),
            ("btn", "MNEXT EMON Config"),
            ("in", t("Buren-WiFi", "Neighbour WiFi")),
        ],
    )
    s += phone(
        230, "WiFiManager", [("txt", "MNEXT EMON Config"), ("btn", "Configure WiFi")]
    )
    s += phone(
        460,
        "Configure WiFi",
        [
            ("in", "SSID: " + t("MijnThuis", "MyHome")),
            ("in", "Password: ••••••••"),
            ("btn", "Save"),
        ],
    )
    s += arrow(185, 170, 228, 170) + arrow(415, 170, 458, 170)
    return svg(640, 340, s)


def fig_app():
    s = phone(
        0,
        t("Energiemeter", "Energy meter"),
        [
            ("txt", "EMON ID"),
            ("in", "A1B2C3-D4E5F6"),
            ("in", t("Naam: Thuis", "Name: Home")),
            ("btn", t("Starten", "Start")),
        ],
    )
    s += phone(
        230,
        "Live",
        [
            ("txt", t("Van het net", "From the grid")),
            ("big", "412 W"),
            ("txt", t("Afgelopen 24 uur", "Last 24 hours")),
            ("bars", ""),
        ],
    )
    s += phone(
        460,
        t("Historie", "History"),
        [
            ("txt", t("Dag · Week · Maand · Jaar", "Day · Week · Month · Year")),
            ("bars", ""),
            ("txt", t("Afname 6,2 kWh", "Import 6.2 kWh")),
        ],
    )
    return svg(640, 340, s)


# ------------------------------------------------------------------ text helpers
def h1(s):
    return f'<h2 class="chapter">{s}</h2>'


def box(kind, s):
    return f'<div class="box {kind}">{s}</div>'


def ul(items):
    return "<ul>" + "".join(f"<li>{i}</li>" for i in items) + "</ul>"


def table(head, rows):
    return (
        "<table><tr>"
        + "".join(f"<th>{h}</th>" for h in head)
        + "</tr>"
        + "".join("<tr>" + "".join(f"<td>{c}</td>" for c in r) + "</tr>" for r in rows)
        + "</table>"
    )


def step(n, title, refs, intro, items, done, extra=""):
    check = t("Controleer", "Check")
    return (
        f'<div class="step"><h3>{t("Stap", "Step")} {n}: {title}</h3><p>{intro}</p>{board(done, refs, "60%")}{extra}'
        f'{ul(items)}<p class="check">☐ <b>{check}</b></p></div>'
    )


def dot(color):
    return f'<span class="dot" style="background:{color}"></span>'


# ------------------------------------------------------------------ body
def screen(name, text):
    """A screenshot of the web page (screens.py) with its explanation next to it."""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "screens", name + ".png"), "rb") as f:
        data = base64.b64encode(f.read()).decode()
    return f'<div class="scr"><img src="data:image/png;base64,{data}" alt="{name}"><div>{text}</div></div>'


def rows(items):
    """Name and explanation pairs: items is a list of (name, nl, en)."""
    return "<dl>" + "".join(f"<dt>{name}</dt><dd>{t(nl, en)}</dd>" for name, nl, en in items) + "</dl>"


def web_chapter():
    o = []
    o.append(
        f"<p>{t('De kit heeft een eigen webpagina. Zet je telefoon of computer op hetzelfde netwerk en ga naar <b>http://p1-meter.local</b> of naar het IP-adres van de kit (zie je router). De pagina werkt zonder internet en is in het Engels. Bovenaan staan vijf tabbladen; op een smal scherm schuif je de rij opzij om <b>Settings</b> te zien.', 'The kit has its own web page. Connect your phone or computer to the same network and go to <b>http://p1-meter.local</b> or to the IP address of the kit (see your router). The page works without internet. It has five tabs at the top; on a narrow screen, slide the row sideways to see <b>Settings</b>.')}</p>"
        f"<p class='cap'>{t('De schermafbeeldingen tonen voorbeeldgegevens; een nieuwere firmware kan iets afwijken.', 'The screenshots show example data; newer firmware may look slightly different.')}</p>"
    )
    o.append(
        box(
            "warn",
            t(
                "<b>Beveiliging.</b> Zonder wachtwoord kan iedereen op je netwerk de instellingen wijzigen en een update starten; de pagina waarschuwt daar dan voor. Stel er een in bij <b>Settings → Password</b>. Ook mét wachtwoord kan iedereen op je netwerk de tabbladen Dashboard, Status, Data en Logging lezen, inclusief je EMON ID. Het verkeer is gewoon HTTP (niet versleuteld): gebruik dus geen wachtwoord dat je ergens anders gebruikt. Maak de kit nooit bereikbaar vanaf internet (geen port forwarding).",
                "<b>Security.</b> Without a password anyone on your network can change the settings and start an update; the page then warns about this. Set one under <b>Settings → Password</b>. Even with a password, anyone on your network can read the Dashboard, Status, Data and Logging tabs, including your EMON ID. The traffic is plain HTTP (not encrypted): do not use a password you use elsewhere. Never make the kit reachable from the internet (no port forwarding).",
            ),
        )
    )

    o.append("<h3>Dashboard</h3>")
    o.append(
        screen(
            "dashboard",
            t(
                "<p>Twee grafieken van de laatste 24 uur:</p>",
                "<p>Two graphs of the last 24 hours:</p>",
            )
            + rows(
                [
                    ("Power (kW)", "netto vermogen. Boven de nullijn (blauw) neem je af van het net, eronder (oranje) lever je terug.", "net power. Above zero (blue) you take from the grid, below (orange) you deliver back."),
                    ("Energy per hour (kWh)", "levering en teruglevering per uur.", "delivery and return delivery per hour."),
                ]
            )
            + t(
                "<p><b>Let op:</b> de grafieken staan alleen in het geheugen van de kit. Bij de knop <b>Restart</b> en bij een firmware-update blijven ze bewaard; na stroomuitval beginnen ze leeg. Ze vullen zich pas als de kit de tijd weet.</p>",
                "<p><b>Note:</b> the graphs exist only in the memory of the kit. They survive the <b>Restart</b> button and a firmware update; after a power failure they start empty. They only fill once the kit knows the time.</p>",
            ),
        )
    )

    o.append("<h3>Status</h3>")
    o.append(
        screen(
            "status-device",
            rows(
                [
                    ("Emon ID", "de sleutel voor de app; <b>Copy</b> kopieert hem (lukt dat niet, selecteer de tekst dan zelf).", "the key for the app; <b>Copy</b> copies it (if that fails, select the text yourself)."),
                    ("Firmware, Uptime, Free memory", "versie (met link naar de wijzigingen), tijd sinds de laatste start en vrij werkgeheugen.", "version (with a link to the changes), time since the last start and free memory."),
                    ("Restart", "herstart de kit, na een bevestiging. Ongeveer een halve minuut worden geen meetgegevens verstuurd.", "restarts the kit after a confirmation. No meter data is sent for about half a minute."),
                    ("Network", "wifi-netwerk met signaalsterkte (dBm: -50 is sterk, -80 is zwak), zendvermogen, gateway en DNS. Na een wisseling van netwerk staat hier of dat gelukt is.", "WiFi network with signal strength (dBm: -50 is strong, -80 is weak), transmit power, gateway and DNS. After a change of network it shows whether that worked."),
                    ("MQTT", "de verbinding met de server: versleuteling, afleveringsgarantie (QoS), tijd tot het volgende bericht, wachtende berichten en per server de toestand. <b>Reconnect</b> verbindt opnieuw.", "the connection with the server: encryption, delivery guarantee (QoS), time to the next message, waiting messages and the state per server. <b>Reconnect</b> connects again."),
                ]
            )
            + t(
                "<p><b>‘certificate not verified’</b> betekent: wel versleuteld, maar de server is niet gecontroleerd. <b>‘Waiting for time synchronisation’</b>: met TLS verstuurt de kit niets voordat hij de tijd weet.</p>",
                "<p><b>‘certificate not verified’</b> means: encrypted, but the server is not checked. <b>‘Waiting for time synchronisation’</b>: with TLS the kit sends nothing before it knows the time.</p>",
            ),
        )
    )
    o.append(
        screen(
            "status-meter",
            rows(
                [
                    ("Meter data", "tijd van het laatste telegram, merk en type van de meter, aantal telegrammen, CRC-fouten en DSMR-versie. De knop <b>Check for meter</b> verschijnt alleen als er geen meter gevonden is; hij probeert 115200 en 9600 baud.", "time of the last telegram, make and type of the meter, number of telegrams, CRC errors and DSMR version. The button <b>Check for meter</b> only appears when no meter is found; it tries 115200 and 9600 baud."),
                    ("TCP Listen Server", "poort en wie er verbonden is (zie Settings → TCP data port).", "port and who is connected (see Settings → TCP data port)."),
                    ("Time", "tijd van de kit (Nederlandse tijd) en de laatste synchronisatie. <b>Sync time now</b> haalt de tijd opnieuw op.", "time of the kit (Dutch time) and the last synchronisation. <b>Sync time now</b> fetches the time again."),
                    ("Updates", "zoeken en installeren van firmware. <b>Check for update now</b> kijkt in het gekozen kanaal; <b>Install update</b> wordt pas actief als er een nieuwe versie is. De kit herstart na het downloaden: haal intussen de stroom er niet af.", "searching and installing firmware. <b>Check for update now</b> looks in the chosen channel; <b>Install update</b> only becomes active when there is a new version. The kit restarts after the download: do not remove power meanwhile."),
                ]
            )
            + t(
                "<p>Een enkele CRC-fout is normaal. Veel fouten wijzen op een slechte kabel of verbinding.</p>",
                "<p>An occasional CRC error is normal. Many errors point to a bad cable or connection.</p>",
            ),
        )
    )

    o.append(f"<h3>{t('Data en Logging', 'Data and Logging')}</h3>")
    o.append(
        screen(
            "data",
            t(
                "<p><b>Data</b> toont de waarden uit het laatste telegram: vermogen en de tellerstanden per tarief. Onderaan staat een link naar dezelfde gegevens als JSON (<code>/data</code>), bijvoorbeeld voor je eigen domotica.</p><p>Een streepje betekent: nog niet ontvangen. Oude meters melden geen DSMR-versie.</p>",
                "<p><b>Data</b> shows the values of the last telegram: power and the meter readings per tariff. At the bottom is a link to the same data as JSON (<code>/data</code>), for example for your own home automation.</p><p>A dash means: not received yet. Old meters do not report a DSMR version.</p>",
            ),
        )
    )
    o.append(
        screen(
            "logging",
            t(
                "<p><b>Logging</b> is het logboek van de kit, nieuwste bovenaan. Kies met de lijst vanaf welk niveau je wilt zien (debug, info, warning, error). <b>Download</b> bewaart wat je ziet als <code>kit-log.json</code>: stuur dat mee als je om hulp vraagt. Er staan geen wachtwoorden in.</p><p><b>Let op:</b> het logboek is klein (20 regels) en is weg na een herstart. Download het dus eerst, en herstart daarna pas.</p>",
                "<p><b>Logging</b> is the event log of the kit, newest first. Choose in the list from which level you want to see events (debug, info, warning, error). <b>Download</b> saves what you see as <code>kit-log.json</code>: send it along when you ask for help. It contains no passwords.</p><p><b>Note:</b> the log is small (20 lines) and is lost after a restart. So download it first, and restart after that.</p>",
            ),
        )
    )

    o.append("<h3>Settings</h3>")
    o.append(
        f"<p>{t('Is er een wachtwoord ingesteld, dan log je hier eerst in (ook nodig voor de knoppen op Status). Na 15 minuten niets doen moet je opnieuw inloggen. Na 5 foute pogingen moet je steeds langer wachten. Elk blok heeft een eigen <b>Save</b>-knop, die pas actief wordt als je iets wijzigt. Wijzigingen gelden direct, zonder herstart.', 'If a password is set, you log in here first (also needed for the buttons on Status). After 15 minutes of inactivity you have to log in again. After 5 wrong attempts you have to wait longer and longer. Each block has its own <b>Save</b> button, which only becomes active when you change something. Changes apply at once, without a restart.')}</p>"
    )
    o.append(
        screen(
            "set-wifi",
            "<h4>WiFi</h4>"
            + rows(
                [
                    ("SSID, Scan", "typ de netwerknaam of tik <b>Scan</b> en kies uit de lijst (met signaalsterkte en slotje). Een verborgen netwerk typ je zelf. Tijdens het zoeken kan de verbinding een paar seconden haperen. Alleen 2,4 GHz.", "type the network name or tap <b>Scan</b> and pick from the list (with signal strength and lock). Type a hidden network yourself. During the scan the connection may stall for a few seconds. 2.4 GHz only."),
                    ("Save WiFi", "de kit probeert het nieuwe netwerk 20 seconden. Lukt het niet, dan gaat hij terug naar het oude. Ga daarna zelf ook naar het nieuwe netwerk en open http://p1-meter.local.", "the kit tries the new network for 20 seconds. If that fails, it goes back to the old one. Then join the new network yourself and open http://p1-meter.local."),
                    ("Adapt TX power to signal", "aan (standaard): de kit kiest zelf het zendvermogen, weinig bij een sterk signaal, veel bij een zwak signaal (2 tot 20 dBm). De lijst is dan grijs en toont de huidige stand.", "on (default): the kit chooses the transmit power itself, little with a strong signal, much with a weak one (2 to 20 dBm). The list is then grey and shows the current level."),
                    ("TX power", "bij uit: vast vermogen. Na een mislukte verbinding gebruikt de kit 10 minuten 11 dBm.", "when off: fixed power. After a failed connection the kit uses 11 dBm for 10 minutes."),
                ]
            ),
        )
    )
    o.append(
        box(
            "warn",
            t(
                "<b>Zendvermogen en stroom.</b> De P1-poort levert weinig stroom (DSMR 5: 250 mA, DSMR 4: 100 mA). <b>Vanaf 16,5 dBm: sluit een externe USB-adapter aan.</b> Valt de spanning weg (brown-out), dan verlaagt de kit zijn maximum met één stap (niet onder 8,5 dBm). Dat gebeurt ook als de stroom uitvalt, of je de stekker eruit trekt, binnen 5 minuten nadat hij boven 11 dBm is gegaan. De pagina meldt dan ‘The power is limited to … dBm after a power problem’. Los eerst de voeding op en klik dan <b>Save TX power</b> om de grens op te heffen. Na een brown-out zoekt de kit ook 24 uur niet zelf naar updates.",
                "<b>Transmit power and supply.</b> The P1 port delivers little current (DSMR 5: 250 mA, DSMR 4: 100 mA). <b>From 16.5 dBm: connect an external USB adapter.</b> When the voltage drops (brown-out), the kit lowers its maximum by one step (not below 8.5 dBm). This also happens when the power fails, or you pull the plug, within 5 minutes after it went above 11 dBm. The page then says ‘The power is limited to … dBm after a power problem’. Fix the supply first, then click <b>Save TX power</b> to lift the limit. After a brown-out the kit also does not look for updates by itself for 24 hours.",
            ),
        )
    )
    o.append(
        screen(
            "set-network",
            "<h4>Network</h4>"
            + rows(
                [
                    ("Device name", "de naam op je netwerk (standaard p1-meter, dus http://p1-meter.local). Heb je twee kits, geef ze dan verschillende namen.", "the name on your network (default p1-meter, so http://p1-meter.local). With two kits, give them different names."),
                    ("IP address", "DHCP (standaard, de router kiest) of een vast adres met subnetmasker, gateway en DNS.", "DHCP (default, the router chooses) or a fixed address with subnet mask, gateway and DNS."),
                    ("DNS servers", "bij DHCP leeg laten. Publieke DNS-servers kennen de namen in je eigen netwerk niet.", "leave empty with DHCP. Public DNS servers do not know the names in your own network."),
                ]
            )
            + t(
                "<p><b>Bevestigen!</b> Na een ander adres (DHCP/vast, IP, masker of gateway) verschijnt een venster met een aftelklok. Open de kit binnen <b>2 minuten</b> op het nieuwe adres en klik <b>Keep these settings</b>. Doe je niets, of herstart de kit intussen, dan komen de oude instellingen terug. Zo sluit je jezelf niet buiten. Kies een vast adres buiten het DHCP-bereik van je router: een dubbel adres merkt de kit niet altijd.</p>",
                "<p><b>Confirm!</b> After a change of address (DHCP/fixed, IP, mask or gateway) a pop-up with a countdown appears. Open the kit on the new address within <b>2 minutes</b> and click <b>Keep these settings</b>. If you do nothing, or the kit restarts meanwhile, the old settings come back. This way you cannot lock yourself out. Choose a fixed address outside the DHCP range of your router: the kit cannot always detect a duplicate address.</p>",
            ),
        )
    )
    o.append(
        screen(
            "set-mqtt",
            "<h4>MQTT</h4>"
            + t(
                "<p>De server die je meetgegevens ontvangt. <b>Voor de app hoef je hier niets te wijzigen:</b> verkeerde gegevens betekenen ‘geen recente data’ in de app.</p>",
                "<p>The server that receives your meter data. <b>For the app you do not need to change anything here:</b> wrong values mean ‘no recent data’ in the app.</p>",
            )
            + rows(
                [
                    ("Host, Port, User, Password", "adres en login. Een leeg wachtwoordveld laat het bewaarde wachtwoord staan.", "address and login. An empty password field keeps the stored password."),
                    ("Encrypt (TLS)", "versleutelde verbinding (standaard aan, poort 8883). De kit heeft dan eerst de tijd van internet nodig. Alleen certificaten van Let's Encrypt worden gecontroleerd goedgekeurd.", "encrypted connection (default on, port 8883). The kit then needs the time from the internet first. Only Let's Encrypt certificates pass the check."),
                    ("Fall back to plain MQTT", "na 3 mislukte pogingen toch onversleuteld, op de <b>Plain port</b> (1883). Je gegevens en wachtwoord zijn dan leesbaar onderweg. Zet uit als je dat niet wilt.", "after 3 failed attempts unencrypted after all, on the <b>Plain port</b> (1883). Your data and password can then be read on the way. Switch off if you do not want that."),
                    ("Delivery", "<i>At least once</i> bewaart ongeveer 10 minuten telegrammen als de server weg is (niet na stroomuitval). <i>At most once</i> gooit ze weg.", "<i>At least once</i> keeps about 10 minutes of telegrams while the server is away (not through a power failure). <i>At most once</i> drops them."),
                    ("Secondary server", "optionele reserveserver; <b>Remove secondary</b> haalt hem weg.", "optional backup server; <b>Remove secondary</b> removes it."),
                ]
            ),
        )
    )
    o.append(
        screen(
            "set-p1",
            "<h4>P1 port</h4>"
            + rows(
                [
                    ("Baud rate", "<i>Not set</i>: de kit zoekt zelf. 115200 voor DSMR 4 en 5, 9600 voor DSMR 2 en 3.", "<i>Not set</i>: the kit searches itself. 115200 for DSMR 4 and 5, 9600 for DSMR 2 and 3."),
                ]
            )
            + "<h4>Remote log</h4>"
            + t(
                "<p>Vanaf welk niveau logregels ook naar de server gaan, voor hulp op afstand. Wachtwoorden, de wifi-naam en IP-adressen gaan niet mee. Zet <i>info</i> of <i>debug</i> alleen tijdelijk aan.</p>",
                "<p>From which level log lines are also sent to the server, for remote support. Passwords, the WiFi name and IP addresses are not sent. Use <i>info</i> or <i>debug</i> only temporarily.</p>",
            )
            + "<h4>TCP data port</h4>"
            + t(
                "<p>Programma’s op je netwerk kunnen op deze poort (standaard 3141) elk telegram meelezen, bijvoorbeeld domotica. <b>Let op:</b> dit is het volledige telegram, inclusief de meternummers, zonder wachtwoord. Naar de server gaan die nummers niet; daar gaan ook gemiddelden over 20 seconden van vermogen, spanning en stroom heen.</p>",
                "<p>Programs on your network can read every telegram on this port (default 3141), for example home automation. <b>Note:</b> this is the full telegram, including the meter identifiers, without a password. The server does not get those identifiers, and it gets 20 second averages of power, voltage and current.</p>",
            ),
        )
    )
    o.append(
        screen(
            "set-update",
            "<h4>Automatic updates</h4>"
            + rows(
                [
                    ("Automatic updates", "aan (standaard): de kit zoekt bij het starten en daarna ongeveer eens per dag, installeert zelf en herstart. Mislukt de nieuwe versie, dan gaat hij terug naar de vorige.", "on (default): the kit looks at start-up and then about once a day, installs by itself and restarts. If the new version fails, it goes back to the previous one."),
                    ("Release channel", "<i>stable</i>: geteste versies (aanbevolen). <i>beta</i>: testversies; die kunnen stoppen met werken, waarna je de kit via USB opnieuw moet flashen. Van een beta terug naar stable kan met de knop <b>Go back to …</b> op Status.", "<i>stable</i>: tested versions (recommended). <i>beta</i>: test versions; they may stop working, after which you have to flash the kit again over USB. From a beta you can go back to stable with the button <b>Go back to …</b> on Status."),
                ]
            )
            + "<h4>Password</h4>"
            + t(
                "<p>8 tot 64 tekens; hier stel je het in, wijzig je het of haal je het weg. <b>Wachtwoord vergeten?</b> Dan helpt alleen een fabrieksreset.</p>",
                "<p>8 to 64 characters; set, change or remove it here. <b>Forgot the password?</b> Then only a factory reset helps.</p>",
            ),
        )
    )
    o.append(f"<h3>{t('Fabrieksreset', 'Factory reset')}</h3>")
    o.append(
        box(
            "warn",
            t(
                "Houd <b>terwijl de kit al aan staat</b> de knop <b>9</b> 5 seconden ingedrukt. Alles wordt gewist: wifi, apparaatnaam en vast adres, MQTT, wachtwoord, update-instellingen en zendvermogen. De kit opent daarna weer het netwerk <b>MNEXT EMON Config</b>. Je EMON ID blijft hetzelfde. <b>Houd knop 9 niet ingedrukt terwijl je de stroom aansluit</b>: dan start de kit in de flashstand en doet hij niets. Haal de stroom eraf en sluit hem opnieuw aan.",
                "Hold button <b>9</b> for 5 seconds <b>while the kit is already running</b>. Everything is erased: WiFi, device name and fixed address, MQTT, password, update settings and transmit power. The kit then opens the network <b>MNEXT EMON Config</b> again. Your EMON ID stays the same. <b>Do not hold button 9 while connecting power</b>: the kit then starts in flashing mode and does nothing. Remove power and connect it again.",
            ),
        )
    )
    return "".join(o)


MANUALS = {
    # kind: (file name nl, file name en)
    "build": ("smartmeter-v3.1.1-bouwhandleiding-nl", "smartmeter-v3.1.1-build-manual-en"),
    "install": ("smartmeter-v3.1.1-installatiehandleiding-nl", "smartmeter-v3.1.1-installation-manual-en"),
}


def title(kind):
    if kind == "build":
        return t("Bouwhandleiding P1-Smartmeter", "P1 Smart Meter build manual")
    return t("Installatiehandleiding P1-Smartmeter", "P1 Smart Meter installation manual")


def asset(path, mime):
    """A file of the web flasher site (logo, font, photo) as a data URI, so both look the same."""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../site", path), "rb") as f:
        return f"data:{mime};base64," + base64.b64encode(f.read()).decode()


def cover(kind):
    sub = (
        t("Bouwpakket SmartMeter v3.1.1: de onderdelen, solderen en opbouwen", "SmartMeter v3.1.1 kit: the parts, soldering and assembly")
        if kind == "build"
        else t("SmartMeter v3.1.1: flashen, instellen, de webpagina van de kit en de app", "SmartMeter v3.1.1: flashing, setting up, the kit's web page and the app")
    )
    return (
        f'<div class="topbar">github.com/AvansETI/p1-meter-v3</div>'
        f'<div class="brand"><img src="{asset("brand/mnext-logo.svg", "image/svg+xml")}" alt="MNEXT"></div>'
        f'<div class="hero" style="background-image:url({asset("brand/hero.jpg", "image/jpeg")})"></div>'
        f'<div class="band"><h1>{title(kind)}</h1><p>{sub}</p></div>'
    )


def closing():
    return (
        '<div class="closing"><div class="cols">'
        f'<img class="logo" src="{asset("brand/mnext-logo.svg", "image/svg+xml")}" alt="MNEXT">'
        f'<div><b>{t("Bezoekadres Breda", "Visiting address Breda")}</b><br>Lovensdijkstraat 63<br>4818 AJ Breda</div>'
        f'<div><b>{t("Bezoekadres Middelburg", "Visiting address Middelburg")}</b><br>Het Groene Woud 1-3<br>4331 NB Middelburg</div>'
        f'<div><b>Contact</b><br>+31885258174<br>info@mnext.nl<br>www.mnext.nl</div></div>'
        f'<div class="powered"><span>Copyright © 2026 MNEXT</span><span>Powered by</span>'
        f'<img src="{asset("brand/avans-wit.png", "image/png")}" alt="Avans Hogeschool">'
        f'<img src="{asset("brand/hz-wit.png", "image/png")}" alt="HZ University of Applied Sciences"></div>'
        f'<p class="small">{t("Foto: chuttersnap op Unsplash. Lettertype: Nunito (SIL Open Font License 1.1).", "Photo: chuttersnap on Unsplash. Font: Nunito (SIL Open Font License 1.1).")}</p></div>'
    )


def ch_safety(o, n):
    o.append(h1(next(n)))
    o.append(
        box(
            "warn",
            t(
                "<b>De soldeerbout is heter dan 300 °C.</b> Pak hem alleen bij het handvat vast en zet hem altijd terug in de standaard.",
                "<b>The soldering iron is hotter than 300 °C.</b> Only hold it by the handle and always put it back in its stand.",
            ),
        )
    )
    o.append(
        ul(
            t(
                [
                    "Werk op een hittebestendige, opgeruimde tafel met goede ventilatie. Adem de rook niet in.",
                    "Draag een veiligheidsbril, vooral bij het afknippen: pootjes schieten weg. Houd het pootje vast terwijl je knipt.",
                    "Niet eten of drinken tijdens het solderen en was daarna je handen.",
                    "Brandwond? Direct minstens 10 minuten koelen met lauw stromend water en meld het.",
                    "De kit werkt op 5 volt. <b>Open nooit de meterkast of de meter</b>: je gebruikt alleen de P1-stekker aan de buitenkant.",
                ],
                [
                    "Work on a heat-resistant, tidy table with good ventilation. Do not inhale the fumes.",
                    "Wear safety glasses, especially when cutting: leg ends fly off. Hold the leg while you cut.",
                    "Do not eat or drink while soldering and wash your hands afterwards.",
                    "Burnt yourself? Cool at least 10 minutes with lukewarm running water and report it.",
                    "The kit runs on 5 volts. <b>Never open the fuse box or the meter</b>: you only use the P1 socket on the outside.",
                ],
            )
        )
    )
    o.append(fig_tools())


def ch_parts(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<p>{t('Leg alle onderdelen op een vel papier en vink ze af. <b>Ref</b> is de naam die ook op de print staat.', 'Put all parts on a sheet of paper and tick them off. <b>Ref</b> is the name that is also printed on the board.')}</p>"
    )
    cards = [
        card(
            "☐ R1 – 3,3 Ω",
            p_res(["orange", "orange", "black", "silver", "brown"]),
            t(
                "1 oranje · 2 oranje · 3 zwart · 4 zilver · 5 bruin",
                "1 orange · 2 orange · 3 black · 4 silver · 5 brown",
            ),
        ),
        card(
            "☐ R2 – 560 Ω",
            p_res(["green", "blue", "black", "black", "brown"]),
            t(
                "1 groen · 2 blauw · 3 zwart · 4 zwart · 5 bruin",
                "1 green · 2 blue · 3 black · 4 black · 5 brown",
            ),
        ),
        card(
            "☐ R3 – 2,2 kΩ",
            p_res(["red", "red", "black", "brown", "brown"]),
            t(
                "1 rood · 2 rood · 3 zwart · 4 bruin · 5 bruin",
                "1 red · 2 red · 3 black · 4 brown · 5 brown",
            ),
        ),
        card(
            "☐ D1, D2, D3, D4 – 1N5817",
            p_diode(),
            t(
                "4 stuks. Zwart rolletje met een zilveren streep. <b>Richting is belangrijk.</b>",
                "4 pieces. Black cylinder with a silver stripe. <b>Direction matters.</b>",
            ),
        ),
        card(
            "☐ U2 – MCP100-300",
            p_to92("MCP100", "300DI", ("1", "2", "3")),
            t(
                "Zwart blokje, 3 pootjes. <b>Lees de opdruk</b>: lijkt op Q2.",
                "Black block, 3 legs. <b>Read the print</b>: looks like Q2.",
            ),
        ),
        card(
            "☐ Q2 – BC557B",
            p_to92("BC", "557B", "CBE"),
            t(
                "Zelfde vorm als U2. Opdruk BC557.",
                "Same shape as U2. Print says BC557.",
            ),
        ),
        card(
            "☐ Q1 – BD140-16",
            p_bd140(),
            t(
                "Plat blokje met een gat, 3 pootjes. Niet de BD139!",
                "Flat block with a hole, 3 legs. Not the BD139!",
            ),
        ),
        card(
            "☐ U3 – MCP1825S-3302E",
            p_reg(),
            t(
                "Groter, met een metalen lip met gat.",
                "Larger, with a metal tab with a hole.",
            ),
        ),
        card(
            "☐ C2 – 1 µF",
            p_cer(),
            t(
                "Klein geel/oranje druppeltje, code 105. Richting maakt niet uit.",
                "Small yellow/orange blob, code 105. Direction does not matter.",
            ),
        ),
        card(
            "☐ C1 – 10000 µF 10 V",
            p_elco(),
            t(
                "Grote elco (6800 µF mag ook). <b>Richting is belangrijk.</b>",
                "Large electrolytic capacitor (6800 µF also allowed). <b>Direction matters.</b>",
            ),
        ),
        card(
            "☐ J1, J2 – RJ12",
            p_rj12(),
            t(
                "2 stuks: stekkerbussen voor de P1-kabel.",
                "2 pieces: sockets for the P1 cable.",
            ),
        ),
        card(
            "☐ " + t("2× female header 1×8", "2× female header 1×8"),
            p_header(True),
            t(
                "Zwarte strip met gaatjes: het voetje voor de LOLIN.",
                "Black strip with holes: the socket for the LOLIN.",
            ),
        ),
        card(
            "☐ " + t("2× male header 1×8", "2× male header 1×8"),
            p_header(False),
            t(
                "Strip met pinnen, zit bij de LOLIN in het zakje.",
                "Strip with pins, comes in the bag with the LOLIN.",
            ),
        ),
        card(
            "☐ U1 – LOLIN C3 Mini",
            lolin(25, 8, 0.9),
            t("De kleine computer met wifi.", "The small computer with WiFi."),
        ),
        card(
            "☐ " + t("Print v3.1.1", "Board v3.1.1"),
            p_pcb(),
            t("Hierop soldeer je alles.", "Everything is soldered onto this."),
        ),
        card(
            "☐ " + t("RJ12-kabel (6-aderig, recht)", "RJ12 cable (6-wire, straight)"),
            p_cable(),
            t("Van de meter naar J1.", "From the meter to J1."),
        ),
    ]
    o.append(f'<div class="grid">{"".join(cards)}</div>')
    o.append(
        box(
            "info",
            t(
                "Twijfel je over een weerstand? Zet de multimeter op <b>Ω</b> en houd de pennen tegen beide pootjes: ongeveer 3,3 · 560 · 2200 (2.2k). Bij 3,3 Ω telt de meter vaak ruim 0,2 Ω van de meetsnoeren mee.",
                "Not sure about a resistor? Set the multimeter to <b>Ω</b> and hold the probes on both legs: about 3.3 · 560 · 2200 (2.2k). At 3.3 Ω the meter often adds some 0.2 Ω of the probe leads.",
            ),
        )
    )


def ch_solder(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<p>{t('Solderen is twee metalen met vloeibaar tin aan elkaar vastmaken. De kunst: <b>verwarm de verbinding, niet het tin</b>.', 'Soldering joins two metals with molten tin. The trick: <b>heat the joint, not the solder</b>.')}</p>"
    )
    o.append(
        table(
            t(
                ["Instelling soldeerbout", "Temperatuur"],
                ["Soldering iron setting", "Temperature"],
            ),
            [
                [
                    t(
                        "Soldeer <b>met</b> lood (Sn60Pb40 / Sn63Pb37)",
                        "Solder <b>with</b> lead (Sn60Pb40 / Sn63Pb37)",
                    ),
                    "<b>330 °C</b>",
                ],
                [
                    t(
                        "<b>Loodvrij</b> soldeer (SnCu, SAC) – aanbevolen",
                        "<b>Lead-free</b> solder (SnCu, SAC) – recommended",
                    ),
                    "<b>350 °C</b>",
                ],
                [
                    t(
                        "Grote of aardvlakken die niet willen vloeien (ringen rond de gaten, J1/J2, C1)",
                        "Large or ground pads that will not flow (J1/J2, C1, U3)",
                    ),
                    t("tijdelijk max. 370 °C", "briefly max. 370 °C"),
                ],
            ],
        )
    )
    o.append(
        f"<p>{t('Soldeer 0,8 mm met harskern. Houd de punt schoon: afvegen aan een vochtige spons of koperwol en er een beetje vers tin op doen. Zet de bout uit als je langer pauzeert.', 'Use 0.8 mm rosin-core solder. Keep the tip clean: wipe it on a damp sponge or brass wool and add a little fresh solder. Switch the iron off during longer breaks.')}</p>"
    )
    o.append(
        f"<h3>{t('Eerst het onderdeel buigen en plaatsen', 'First bend and place the part')}</h3>{fig_bend()}"
    )
    o.append(
        f"<h3>{t('Solderen in vier stappen (samen ongeveer 3 seconden)', 'Soldering in four steps (about 3 seconds together)')}</h3>"
    )
    four = [
        (
            True,
            False,
            False,
            t(
                "<b>1.</b> Punt tegen pad <i>én</i> pootje, 1 seconde.",
                "<b>1.</b> Tip against pad <i>and</i> leg, 1 second.",
            ),
        ),
        (
            True,
            True,
            False,
            t(
                "<b>2.</b> Tin aan de andere kant tegen de verbinding.",
                "<b>2.</b> Feed solder into the joint from the other side.",
            ),
        ),
        (
            True,
            False,
            True,
            t(
                "<b>3.</b> Genoeg? Eerst het tin weghalen.",
                "<b>3.</b> Enough? Remove the solder first.",
            ),
        ),
        (
            False,
            False,
            True,
            t(
                "<b>4.</b> Dan de bout. Niet bewegen tot het gestold is.",
                "<b>4.</b> Then the iron. Do not move until it has set.",
            ),
        ),
    ]
    o.append(
        '<div class="four">'
        + "".join(
            f"<div>{joint_scene(i, s, c)}<br>{txt}</div>" for i, s, c, txt in four
        )
        + "</div>"
    )
    o.append(
        f"<h3>{t('Zo herken je een goede las', 'How to recognise a good joint')}</h3>{fig_quality()}"
    )
    o.append(
        ul(
            t(
                [
                    "Fout? Verwarm opnieuw (eventueel met een beetje vers tin). Te veel tin of een brug verwijder je met soldeerlint (desoldeerlitze): lint erop, bout op het lint.",
                    "Houd de bout niet langer dan 5 seconden op één punt; laat het onderdeel daarna even afkoelen.",
                    "Oefen eerst een paar lassen op een stukje gaatjesprint als dat kan.",
                ],
                [
                    "Mistake? Reheat (with a little fresh solder if needed). Remove excess solder or a bridge with desoldering braid: braid on top, iron on the braid.",
                    "Do not keep the iron on one point for more than 5 seconds; then let the part cool.",
                    "Practise a few joints on a scrap of perfboard first if you can.",
                ],
            )
        )
    )
    o.append(
        f"<h3>{t('Pootjes afknippen: vlak boven de kegel', 'Cut the legs: just above the cone')}</h3>{fig_cut()}"
    )


def ch_rules(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<p>{t('Onderdelen komen aan de <b>bovenkant</b> (waar de witte omtrekken en namen staan). Solderen doe je aan de <b>onderkant</b>. Alleen bij de headers op de LOLIN is het anders. In de tekeningen kijk je op de bovenkant, met de RJ12-bussen boven.', 'Parts go on the <b>top</b> (with the white outlines and names). You solder on the <b>bottom</b>. Only the headers on the LOLIN are different. The drawings look at the top side, with the RJ12 sockets up.')}</p>"
    )
    o.append(board((), (), "75%"))
    o.append(
        ul(
            t(
                [
                    "<b>Van laag naar hoog</b> solderen: dan ligt de print vlak als je hem omdraait.",
                    "Een <b>vierkant</b> soldeervlak is pin 1 (bij diodes: de K, bij C1: de +).",
                    "Steeds: plaatsen → controleren op richting en plaats → omdraaien → <b>één</b> pootje solderen → kijken of het recht en vlak zit → de rest → knippen.",
                    "Soldeerde je iets verkeerd om, vraag dan hulp bij het verwijderen: trek niet aan het onderdeel.",
                ],
                [
                    "Solder <b>from low to high</b>: the board then lies flat when you turn it over.",
                    "A <b>square</b> pad is pin 1 (diodes: K, C1: +).",
                    "Always: place → check direction and position → turn over → solder <b>one</b> leg → check that it sits straight and flat → the rest → cut.",
                    "Soldered something the wrong way round? Ask for help to remove it: do not pull on the part.",
                ],
            )
        )
    )
    o.append(
        f"<h3>{t('Drie onderdelen met een richting', 'Parts with a direction')}</h3>{fig_polarity()}"
    )


def ch_assembly(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<p>{t('Het gele streepjeskader geeft aan wat je in die stap plaatst. Vaag getekende onderdelen zitten er al.', 'The yellow dashed frame shows what you place in that step. Faded parts are already mounted.')}</p>"
    )
    done = []

    def add(num, title, refs, intro, items, extra=""):
        done.extend(refs)
        o.append(step(num, title, refs, intro, items, list(done), extra))

    add(
        1,
        t("Weerstanden R1, R2, R3", "Resistors R1, R2, R3"),
        ["R1", "R2", "R3"],
        t(
            "Plat op de print. Een weerstand heeft geen richting.",
            "Flat on the board. A resistor has no direction.",
        ),
        t(
            [
                "R1 (3,3 Ω) komt bovenaan, onder D1; de gaten staan hier verder uit elkaar.",
                "R2 (560 Ω) boven, R3 (2,2 kΩ) eronder. Niet verwisselen: controleer de kleuren.",
            ],
            [
                "R1 (3.3 Ω) goes near the top, below D1; its holes are further apart.",
                "R2 (560 Ω) above, R3 (2.2 kΩ) below it. Do not swap them: check the colours.",
            ],
        ),
    )
    add(
        2,
        t("Diodes D1, D2, D3, D4", "Diodes D1, D2, D3, D4"),
        ["D3", "D1", "D2", "D4"],
        t(
            "<b>Let op de richting.</b> De streep op de diode komt op de kant van de streep (K) op de print.",
            "<b>Watch the direction.</b> The stripe on the diode goes to the side of the stripe (K) on the board.",
        ),
        t(
            [
                "<b>D1: streep RECHTS</b> (gaten het verst uit elkaar).",
                "<b>D2: streep RECHTS.</b>",
                "<b>D3: streep LINKS.</b>",
                "<b>D4: streep LINKS.</b>",
                "Eerst alle vier plaatsen, dan samen controleren, dan pas solderen.",
            ],
            [
                "<b>D1: stripe RIGHT</b> (holes furthest apart).",
                "<b>D2: stripe RIGHT.</b>",
                "<b>D3: stripe LEFT.</b>",
                "<b>D4: stripe LEFT.</b>",
                "Place all four, check them together, only then solder.",
            ],
        ),
    )
    add(
        3,
        "U2 (MCP100) " + t("en", "and") + " Q2 (BC557B)",
        ["U2", "Q2"],
        t(
            "Ze lijken op elkaar: <b>lees eerst de opdruk</b>.",
            "They look alike: <b>read the print first</b>.",
        ),
        t(
            [
                "Bij beide wijst de <b>platte kant (met opdruk) naar de onderrand</b> van de print, zoals de witte omtrek.",
                "Q2 (BC557B) komt boven het midden, U2 (MCP100) onderaan.",
                "Duw ze niet helemaal tot op de print: ongeveer 3 mm pootje boven de print is goed.",
                "Soldeer kort (max. 3 s per pootje) en controleer dat de drie lassen elkaar niet raken.",
            ],
            [
                "For both, the <b>flat side (with print) faces the bottom edge</b> of the board, like the white outline.",
                "Q2 (BC557B) goes just above the middle, U2 (MCP100) near the bottom.",
                "Do not push them all the way down: about 3 mm of leg above the board is fine.",
                "Solder briefly (max. 3 s per leg) and check that the three joints do not touch.",
            ],
        ),
    )
    add(
        4,
        "C2 (1 µF)",
        ["C2"],
        t(
            "Rechtsonder, naast waar straks U3 komt.",
            "Bottom right, next to where U3 will go.",
        ),
        t(
            [
                "Richting maakt niet uit. (Heb je een tantaalcondensator met een +? Dan de + links.)"
            ],
            [
                "Direction does not matter. (Got a tantalum capacitor marked +? Then + on the left.)"
            ],
        ),
    )
    add(
        5,
        t(
            "De twee female headers (voetje voor de LOLIN)",
            "The two female headers (socket for the LOLIN)",
        ),
        ["HDR"],
        t(
            "Het voetje zorgt dat je de LOLIN er altijd weer uit kunt halen.",
            "The socket lets you take the LOLIN out again.",
        ),
        t(
            [
                "Soldeer van elke strip eerst <b>één</b> pin, en controleer dat hij loodrecht en vlak zit. Corrigeer zo nodig door die pin opnieuw te verwarmen.",
                "Handig: steek de twee male headers (en de LOLIN los erbovenop) in de strips, dan staan ze precies op afstand.",
                "Soldeer daarna alle 16 pinnen.",
            ],
            [
                "Solder <b>one</b> pin of each strip first and check that it stands upright and flat. Reheat that pin to correct it.",
                "Handy: put the two male headers (with the LOLIN loosely on top) into the strips so that the spacing is exact.",
                "Then solder all 16 pins.",
            ],
        ),
    )
    add(
        6,
        t("RJ12-bussen J1 en J2", "RJ12 sockets J1 and J2"),
        ["J1", "J2"],
        t(
            "De openingen wijzen naar de bovenrand van de print.",
            "The openings face the top edge of the board.",
        ),
        t(
            [
                "Klik elke bus met zijn twee plastic pennen <b>plat</b> tegen de print.",
                "Soldeer de zes contacten. Ze zitten dicht bij elkaar: let op soldeerbruggen.",
            ],
            [
                "Snap each socket with its two plastic pegs <b>flat</b> onto the board.",
                "Solder the six contacts. They are close together: watch out for solder bridges.",
            ],
        ),
    )
    add(
        7,
        "Q1 (BD140-16)",
        ["Q1"],
        t("Staand, onder R1.", "Upright, below R1."),
        t(
            [
                "<b>Opdruk naar de onderrand</b>, de metalen/kale kant naar R1 (bovenrand).",
                "Leesbaar van onderaf: pootjes E – C – B van links naar rechts.",
            ],
            [
                "<b>Print faces the bottom edge</b>, the metal/bare side faces R1 (top edge).",
                "Read from below: legs E – C – B from left to right.",
            ],
        ),
    )
    add(
        8,
        "U3 (MCP1825S)",
        ["U3"],
        t("Staand, onderaan naast C2.", "Upright, at the bottom next to C2."),
        t(
            [
                "<b>Metalen lip naar het midden van de print</b> (naar U2), opdruk naar de buitenrand.",
                "Het onderdeel staat ongeveer 16 mm hoog. Er is geen koelplaat nodig.",
            ],
            [
                "<b>Metal tab towards the middle of the board</b> (towards U2), print towards the outer edge.",
                "The part stands about 16 mm high. No heatsink needed.",
            ],
        ),
    )
    add(
        9,
        t("De grote condensator C1 (liggend)", "The large capacitor C1 (lying down)"),
        ["C1"],
        t(
            "<b>Het belangrijkste onderdeel om goed om te houden.</b> Verkeerd om kan hij heet worden en openbarsten.",
            "<b>The most important part to get the right way round.</b> Reversed, it can get hot and burst.",
        ),
        t(
            [
                "Buig beide pootjes op ongeveer 2,5 mm van de condensator 90° om (houd het pootje bij de behuizing vast met een tangetje).",
                "<b>+ (lange poot) in het vierkante vlak, links</b> bij het + teken. De streep met − komt <b>rechts</b>.",
                "De condensator ligt op de print en wijst naar de onderrand. Eventueel vastzetten met een druppel siliconenlijm.",
            ],
            [
                "Bend both legs 90° about 2.5 mm from the capacitor (hold the leg at the body with small pliers).",
                "<b>+ (long leg) into the square pad, left</b>, next to the + sign. The stripe with − is on the <b>right</b>.",
                "The capacitor lies on the board, pointing to the bottom edge. Optionally fix it with a drop of silicone glue.",
            ],
        ),
    )


def ch_headers(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<p>{t('De LOLIN wordt zonder pinnen geleverd. Gebruik de hoofdprint als mal, dan staan de pinnen vanzelf recht. <b>De kit mag niet aan stroom zitten.</b>', 'The LOLIN comes without pins soldered. Use the main board as a jig, so the pins are straight automatically. <b>The kit must not be powered.</b>')}</p>"
    )
    o.append(fig_header_lolin())
    o.append(
        ul(
            t(
                [
                    "Is de strip langer dan 8 pinnen: breek hem op de inkeping af op 8.",
                    "Steek de <b>lange</b> kant van beide male headers in de female headers op de print.",
                    "Leg de LOLIN erop met de <b>onderdelen naar boven</b> en de <b>USB-C-stekker links</b> (naar de rand van de print).",
                    "Soldeer eerst twee pinnen schuin tegenover elkaar. Controleer of de LOLIN vlak ligt.",
                    "Soldeer dan alle 16 pinnen: kort verwarmen, weinig tin. Raak de metalen onderdelen op de LOLIN niet aan.",
                    "Trek de LOLIN er daarna recht omhoog uit, links en rechts om de beurt een klein beetje (niet wrikken aan de USB-stekker).",
                ],
                [
                    "If the strip is longer than 8 pins: break it at the notch to 8.",
                    "Put the <b>long</b> side of both male headers into the female headers on the board.",
                    "Lay the LOLIN on top with the <b>components up</b> and the <b>USB-C connector on the left</b> (towards the board edge).",
                    "Solder two diagonally opposite pins first. Check that the LOLIN lies flat.",
                    "Then solder all 16 pins: short heating, little solder. Do not touch the parts on the LOLIN.",
                    "Then pull the LOLIN straight up, a little on the left and right in turn (do not lever on the USB connector).",
                ],
            )
        )
    )
    o.append(
        f'<div class="center">{svg(270, 190, lolin(18, 6, 1.0), "45%")}<div class="cap">{t("Bovenaanzicht van de LOLIN C3 Mini (vereenvoudigd)", "Top view of the LOLIN C3 Mini (simplified)")}</div></div>'
    )


def ch_inspection(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<p>{t('Doe dit <b>zonder LOLIN en zonder stroom</b>, vóór je iets aansluit.', 'Do this <b>without the LOLIN and without power</b>, before you connect anything.')}</p>"
    )
    o.append(
        ul(
            t(
                [
                    "☐ Bekijk elke las bij goed licht (of met een loep): glanzende kegel, geen bruggen, geen vergeten pootjes.",
                    "☐ Diodes: D1 en D2 streep rechts, D3 en D4 streep links.",
                    "☐ C1: − streep rechts. Q1, U3, Q2, U2 staan zoals in de tekeningen.",
                    "☐ Geen losse afgeknipte pootjes op de print.",
                ],
                [
                    "☐ Inspect every joint in good light (or with a magnifier): shiny cone, no bridges, no forgotten legs.",
                    "☐ Diodes: D1 and D2 stripe right, D3 and D4 stripe left.",
                    "☐ C1: − stripe right. Q1, U3, Q2, U2 as in the drawings.",
                    "☐ No loose cut-off legs on the board.",
                ],
            )
        )
    )
    marks = ""
    for x, y, lab in (
        (101.219, 73.025, "GND"),
        (107.34, 51.61, "A"),
        (107.34, 74.47, "B"),
        (150.45, 31.4, "C"),
    ):
        marks += (
            C(X(x), Y(y), 17, "none", "#ff6b00", 5)
            + R(X(x) - 24, Y(y) + (23 if lab == "C" else -47), 48, 24, "#ff6b00", rx=5)
            + T(X(x), Y(y) + (40 if lab == "C" else -30), lab, 15, "#fff", bold=True)
        )
    o.append(board([r for r in ALL], (), "75%", marks))
    o.append(
        f"<p>{t('Multimeter op de pieptoon (doorgangsmeting). Zwarte pen op <b>GND</b> (gouden ring), rode pen op het meetpunt.', 'Multimeter on continuity (beep). Black probe on <b>GND</b> (gold ring), red probe on the test point.')}</p>"
    )
    o.append(
        table(
            t(["Meetpunt", "Goed resultaat"], ["Test point", "Good result"]),
            [
                [
                    t(
                        "A – linker gaatje van de bovenste header (3V3)",
                        "A – leftmost hole of the upper header (3V3)",
                    ),
                    t("geen aanhoudende piep", "no continuous beep"),
                ],
                [
                    t(
                        "B – linker gaatje van de onderste header (5V)",
                        "B – leftmost hole of the lower header (5V)",
                    ),
                    t("geen piep", "no beep"),
                ],
                [
                    t("C – + pootje van C1", "C – + leg of C1"),
                    t(
                        "hooguit heel even een piepje (C1 laadt), daarna stil",
                        "at most a very short beep (C1 charging), then silent",
                    ),
                ],
            ],
        )
    )
    o.append(
        box(
            "warn",
            t(
                "Blijft het piepen? Dan is er kortsluiting. Sluit niets aan, zoek een soldeerbrug of verkeerd geplaatst onderdeel en laat een begeleider meekijken.",
                "Does it keep beeping? Then there is a short circuit. Connect nothing, look for a solder bridge or misplaced part and ask a supervisor.",
            ),
        )
    )


def ch_flashing(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<p>{t('Flashen is het programma (de firmware) op de LOLIN zetten. Dat gaat in de browser; je hoeft niets te installeren. De LOLIN zit hierbij <b>los</b> (niet op de print).', 'Flashing means putting the program (firmware) onto the LOLIN. It works in the browser; nothing needs to be installed. The LOLIN is <b>loose</b> (not on the board) while you do this.')}</p>"
    )
    s = (
        R(20, 30, 200, 130, "#adb5bd", "#333", 2, 8)
        + R(32, 42, 176, 106, "#fff")
        + R(32, 42, 176, 22, "#293d66")
        + T(120, 58, "Chrome / Edge", 12, "#fff")
        + R(60, 90, 120, 30, "#d9480f", rx=6)
        + T(120, 110, "Install", 14, "#fff", bold=True)
        + R(5, 160, 230, 14, "#868e96")
    )
    s += (
        P("M 220 150 C 300 190, 300 100, 392 100", "none", "#222", 8)
        + R(382, 90, 26, 20, METAL)
        + lolin(405, 20, 0.9)
        + T(310, 190, t("USB-C datakabel", "USB-C data cable"), 14, bold=True)
    )
    o.append(svg(640, 200, s))
    o.append(
        "<ol>"
        + "".join(
            f"<li>{i}</li>"
            for i in t(
                [
                    "Gebruik <b>Chrome of Edge</b> op een computer (of Chrome op Android). Firefox en Safari werken niet.",
                    "Sluit de LOLIN met een USB-C-<b>datakabel</b> aan (een kabel die alleen oplaadt werkt niet).",
                    "Ga naar <b>https://avanseti.github.io/p1-meter-v3/</b>.",
                    "Klik op <b>Install version …</b> (kies de stabiele versie, geen bèta).",
                    "Kies de seriële poort van de LOLIN (vaak ‘USB JTAG/serial debug unit’) en klik <b>Verbinden</b>. Bevestig de installatie.",
                    "Wacht tot de balk op 100 % staat. Alle oude instellingen worden gewist.",
                    "Druk kort op <b>RST</b>. De led laat een kleurenreeks zien, knippert blauw en blijft daarna blauw: <b>gelukt!</b>",
                ],
                [
                    "Use <b>Chrome or Edge</b> on a computer (or Chrome on Android). Firefox and Safari do not work.",
                    "Connect the LOLIN with a USB-C <b>data</b> cable (a charge-only cable does not work).",
                    "Go to <b>https://avanseti.github.io/p1-meter-v3/</b>.",
                    "Click <b>Install version …</b> (choose the stable version, not a beta).",
                    "Choose the serial port of the LOLIN (often ‘USB JTAG/serial debug unit’) and click <b>Connect</b>. Confirm the installation.",
                    "Wait until the bar reaches 100 %. All old settings are erased.",
                    "Briefly press <b>RST</b>. The LED shows a series of colours, flashes blue and then stays blue: <b>done!</b>",
                ],
            )
        )
        + "</ol>"
    )
    o.append(
        box(
            "info",
            t(
                "<b>Wordt de poort niet gevonden?</b> Houd de knop <b>9</b> ingedrukt, druk kort op <b>RST</b>, laat <b>9</b> los en probeer opnieuw.",
                "<b>Port not found?</b> Hold button <b>9</b>, briefly press <b>RST</b>, release <b>9</b> and try again.",
            ),
        )
    )
    o.append(
        f"<h3>{t('De LOLIN op de print zetten', 'Putting the LOLIN on the board')}</h3><p>{t('Haal de USB-kabel los. Zet de LOLIN in de female headers met de <b>USB-C-stekker links</b>, aan de rand van de print. Alle 16 pinnen moeten in een gaatje zitten, niets ernaast. Duw recht omlaag. Je bouwpakket is klaar!', 'Unplug the USB cable. Put the LOLIN into the female headers with the <b>USB-C connector on the left</b>, at the edge of the board. All 16 pins must be in a hole, none beside it. Push straight down. Your kit is finished!')}</p>"
    )
    o.append(board(ALL, (), "45%", lolin(X(99.1), Y(50.2), 34.3 * S / 240)))


def ch_commissioning(o, n):
    o.append(h1(next(n)))
    o.append(
        f"<h3>{t('A. Stroom geven en de led lezen', 'A. Powering up and reading the LED')}</h3>"
    )
    o.append(
        f"<p>{t('Doe de eerste keer met een <b>USB-C-adapter</b> (telefoonlader, 5 V). Zo stel je de kit rustig in, ook ver van de meter.', 'The first time, use a <b>USB-C adapter</b> (phone charger, 5 V). This way you can set up the kit at ease, away from the meter.')}</p>"
    )
    o.append(
        table(
            t(["Led", "Betekenis"], ["LED", "Meaning"]),
            [
                [
                    dot("linear-gradient(90deg,red,yellow,green,blue,magenta)")
                    + t("kleurenreeks", "colour sweep"),
                    t("de kit start op", "the kit is starting"),
                ],
                [
                    dot("#1c63d6") + t("blauw (blijft aan)", "blue (steady)"),
                    t(
                        "zoekt wifi of wacht op instellen",
                        "searching WiFi or waiting to be set up",
                    ),
                ],
                [
                    dot("#2b8a3e")
                    + t(
                        "groen knippert (1 s aan, 1 s uit)",
                        "green blinking (1 s on, 1 s off)",
                    ),
                    t(
                        "wifi gevonden, verbinding met de server wordt opgebouwd",
                        "WiFi found, connecting to the server",
                    ),
                ],
                [
                    dot("#2b8a3e") + t("korte groene flits", "short green flash"),
                    t(
                        "er is een meetbericht van de meter verwerkt",
                        "a reading from the meter was processed",
                    ),
                ],
                [
                    dot("#d62828") + t("rode flits", "red flash"),
                    t("geen verbinding met de server", "no connection to the server"),
                ],
                [
                    dot("#fff") + t("uit", "off"),
                    t("normaal: alles in rust", "normal: idle"),
                ],
            ],
        )
    )
    o.append(f"<h3>{t('B. Wifi instellen', 'B. Setting up WiFi')}</h3>")
    o.append(
        "<ol>"
        + "".join(
            f"<li>{i}</li>"
            for i in t(
                [
                    "Wacht tot de led blauw blijft.",
                    "Verbind je telefoon met het wifi-netwerk <b>MNEXT EMON Config</b> (geen wachtwoord).",
                    "Het instelscherm opent vanzelf. Zo niet: ga in de browser naar <b>http://192.168.4.1</b>. Meldt je telefoon ‘geen internet’, blijf dan toch verbonden.",
                    "Tik <b>Configure WiFi</b>, kies je thuisnetwerk, vul het wachtwoord in en tik <b>Save</b>.",
                    "Alleen <b>2,4 GHz</b>-netwerken werken. Het scherm sluit na 5 minuten; haal dan even de stroom eraf en begin opnieuw.",
                ],
                [
                    "Wait until the LED stays blue.",
                    "Connect your phone to the WiFi network <b>MNEXT EMON Config</b> (no password).",
                    "The setup page opens by itself. If not: go to <b>http://192.168.4.1</b> in the browser. If your phone says ‘no internet’, stay connected anyway.",
                    "Tap <b>Configure WiFi</b>, choose your home network, enter the password and tap <b>Save</b>.",
                    "Only <b>2.4 GHz</b> networks work. The portal closes after 5 minutes; then remove the power briefly and start again.",
                ],
            )
        )
        + "</ol>"
    )
    o.append(fig_wifi())
    o.append(f"<h3>{t('C. Je EMON ID noteren', 'C. Writing down your EMON ID')}</h3>")
    o.append(
        f"<p>{t('Zet je telefoon of computer op je thuisnetwerk en ga naar <b>http://p1-meter.local</b> (oudere firmware: diy_smartmeter.local; lukt dat niet, gebruik dan het IP-adres van de kit uit je router). Bij <b>Status</b> staat de <b>Emon ID</b>: <code>2026-MNEXT-EMON-V02-XXXXXX-XXXXXX</code>. Je hebt vooral de laatste twee blokjes van 6 tekens nodig.', 'Connect your phone or computer to your home network and go to <b>http://p1-meter.local</b> (older firmware: diy_smartmeter.local) (if that fails, use the IP address of the kit from your router). Under <b>Status</b> you find the <b>Emon ID</b>: <code>2026-MNEXT-EMON-V02-XXXXXX-XXXXXX</code>. You mainly need the last two blocks of 6 characters.')}</p>"
    )
    o.append(
        '<div class="write">EMON ID: &nbsp; _ _ _ _ _ _ &nbsp;–&nbsp; _ _ _ _ _ _</div>'
    )
    o.append(
        box(
            "warn",
            t(
                "Je EMON ID is een soort sleutel: wie hem kent, kan je verbruik bekijken. Deel hem niet en zet er geen foto van online. Stel op de pagina van de kit ook een wachtwoord in (niet een wachtwoord dat je elders gebruikt).",
                "Your EMON ID works like a key: anyone who knows it can see your energy use. Do not share it or post a photo of it. Also set a password on the kit's page (not one you use elsewhere).",
            ),
        )
    )
    o.append(
        f"<h3>{t('D. Aansluiten op de slimme meter', 'D. Connecting to the smart meter')}</h3>{fig_connect()}"
    )
    o.append(
        ul(
            t(
                [
                    "Haal de USB-adapter los. Steek de RJ12-kabel in <b>J1 (METER)</b> en in de <b>P1-poort</b> van de meter.",
                    "Nieuwere meters (DSMR 5) geven zelf stroom. Blijft de led uit of start de kit steeds opnieuw, dan geeft jouw meter te weinig stroom: sluit óók de USB-adapter aan. Dat mag tegelijk.",
                    "<b>J2 (DOORLUS)</b> is voor een tweede P1-apparaat, als je dat hebt.",
                    "Controleer na een minuut op de pagina van de kit dat er meetberichten binnenkomen (groene flits). Gebeurt er niets, gebruik dan de zoekfunctie voor de meter op die pagina.",
                ],
                [
                    "Unplug the USB adapter. Put the RJ12 cable into <b>J1 (METER)</b> and into the <b>P1 port</b> of the meter.",
                    "Newer meters (DSMR 5) supply power themselves. If the LED stays off or the kit keeps restarting, your meter gives too little power: connect the USB adapter <b>as well</b>. Both at once is allowed.",
                    "<b>J2 (DOORLUS)</b> is for a second P1 device, if you have one.",
                    "After a minute, check on the kit's page that readings arrive (green flash). If nothing happens, use the meter search on that page.",
                ],
            )
        )
    )
    o.append(
        box(
            "info",
            t(
                "<b>Opnieuw beginnen (fabrieksinstellingen):</b> houd terwijl de kit aan staat de knop <b>9</b> 5 seconden ingedrukt. Wifi, instellingen en wachtwoord worden gewist (zie het volgende hoofdstuk). Gebruik een niet-geleidend staafje als de kit in een behuizing zit.",
                "<b>Start over (factory reset):</b> while the kit is powered, hold button <b>9</b> for 5 seconds. WiFi, settings and password are erased (see the next chapter). Use a non-conductive stick if the kit is in an enclosure.",
            ),
        )
    )


def ch_web(o, n):
    o.append(h1(next(n)))
    o.append(web_chapter())


# Keep this chapter in step with the app (AvansETI/p1-meter-app): every change a user can see belongs here.
def ch_app(o, n):
    def h3(nl, en):
        o.append(f"<h3>{t(nl, en)}</h3>")

    def p(nl, en):
        o.append(f"<p>{t(nl, en)}</p>")

    def items(nl, en):
        o.append(ul(t(nl, en)))

    o.append(h1(next(n)))
    p(
        "De app <b>Energiemeter</b> is een <i>progressive web app</i>: een website die je als app kunt installeren. Geen appwinkel en geen account. Je ziet er je stroom (afname en teruglevering) en, als je meter dat doorgeeft, je gas.",
        "The <b>Energy meter</b> app is a <i>progressive web app</i>: a website that you can install as an app. No app store and no account. It shows your electricity (import and feed-in) and, if your meter reports it, your gas.",
    )

    h3("Openen en je meter koppelen", "Opening it and linking your meter")
    o.append(
        "<ol>"
        + "".join(
            f"<li>{i}</li>"
            for i in t(
                [
                    "Ga naar <b>https://p1-meter.sendlab.nl</b>.",
                    "Typ bij <b>EMON ID</b> de 12 tekens (hoofdletters en streepjes maken niet uit) of plak de hele ID.",
                    "Geef eventueel een naam, bijvoorbeeld ‘Thuis’, en tik <b>Starten</b>.",
                    "‘Geen gegevens gevonden’? Een nieuwe kit heeft even nodig: wacht een paar minuten en probeer opnieuw. Na te veel foute pogingen moet je een uur wachten.",
                    "‘Je kit is gevonden, maar stuurt nog geen meterdata’? De kit is verbonden, maar krijgt niets van de meter. Controleer of de RJ12-kabel in de P1-poort zit en of de poort van de meter aan staat. Dit telt niet mee als foute poging.",
                ],
                [
                    "Go to <b>https://p1-meter.sendlab.nl</b>.",
                    "Under <b>EMON ID</b>, type the 12 characters (case and dashes do not matter) or paste the whole ID.",
                    "Optionally give a name, for example ‘Home’, and tap <b>Start</b>.",
                    "‘No data found’? A new kit needs a moment: wait a few minutes and try again. After too many wrong attempts you have to wait an hour.",
                    "‘Your kit was found, but it sends no meter data yet’? The kit is connected but receives nothing from the meter. Check that the RJ12 cable is in the P1 port and that the port of the meter is switched on. This does not count as a wrong attempt.",
                ],
            )
        )
        + "</ol>"
    )
    o.append(
        box(
            "warn",
            t(
                "<b>Je EMON ID is je sleutel.</b> Er is geen wachtwoord: wie het EMON ID kent, kan je verbruik zien en je naam, tarieven en instellingen lezen en wijzigen. Deel het niet en zet niets gevoeligs in de naam.",
                "<b>Your EMON ID is your key.</b> There is no password: whoever knows the EMON ID can see your usage and read and change your name, tariffs and settings. Do not share it and put nothing sensitive in the name.",
            ),
        )
    )
    o.append(
        fig_app()
        + f'<div class="cap center">{t("Schematische weergave; de echte schermen kunnen er iets anders uitzien.", "Schematic view; the real screens may look slightly different.")}</div>'
    )

    h3("Als app installeren", "Installing as an app")
    o.append(
        table(
            t(["Apparaat", "Zo doe je het"], ["Device", "How"]),
            [
                ["iPhone / iPad", t("Tik op <b>Deel</b> → <b>Zet op beginscherm</b> → <b>Voeg toe</b>.", "Tap <b>Share</b> → <b>Add to Home Screen</b> → <b>Add</b>.")],
                ["Android", t("Tik op <b>Installeren</b> in de melding, of menu ⋮ → <b>App installeren</b>.", "Tap <b>Install</b> in the banner, or menu ⋮ → <b>Install app</b>.")],
                [t("Computer (Chrome/Edge)", "Computer (Chrome/Edge)"), t("Het installatie-icoon rechts in de adresbalk.", "The install icon at the right of the address bar.")],
                ["Mac (Safari)", t("<b>Archief</b> → <b>Voeg toe aan Dock</b>.", "<b>File</b> → <b>Add to Dock</b>.")],
            ],
        )
    )
    p(
        "Later installeren kan via <b>Instellingen → App → App installeren</b>. De app werkt zichzelf bij; na een update zie je ‘Bijgewerkt naar versie …’.",
        "You can also install later with <b>Settings → App → Install app</b>. The app updates itself; after an update you see ‘Updated to version …’.",
    )

    h3("De weg in de app", "Finding your way")
    p(
        "Op een telefoon staan onderaan <b>Live</b>, <b>Historie</b>, <b>Analyse</b> en <b>Instellingen</b>. Op een breed scherm staat het menu links, met ook <b>Loggings</b> en <b>Over</b>.",
        "On a phone, <b>Live</b>, <b>History</b>, <b>Analyse</b> and <b>Settings</b> are at the bottom. On a wide screen the menu is on the left, with <b>Logs</b> and <b>About</b> as well.",
    )

    h3("Live", "Live")
    items(
        [
            "Wat je nu <b>van het net</b> haalt of <b>terug aan het net</b> levert. ‘Live’ betekent: de laatste meting is jonger dan 5 minuten. Anders staat er ‘geen recente data’ met het tijdstip.",
            "De totalen van de dag (afname, teruglevering, netto, gas), de grafiek van het vermogen over de laatste 24 uur en het gas per uur. De meter geeft de gasstand één keer per uur door, dus gas verschijnt ongeveer een uur later.",
            "Met ingevulde tarieven: de <b>kosten van vandaag</b>.",
            "<b>Terugkijken per dag:</b> de knoppen vorige/volgende dag, de datumkiezer of swipen. Je ziet dan ook de piek van afname en teruglevering en het gemiddelde vermogen. <b>Nu</b> brengt je terug.",
            "Houd in een grafiek je vinger of muis op een punt om de waarde te zien. Dat werkt in alle grafieken.",
        ],
        [
            "What you draw <b>from the grid</b> or send <b>back to the grid</b> right now. ‘Live’ means the latest reading is less than 5 minutes old. Otherwise it says ‘no recent data’ with the time.",
            "The totals of the day (import, export, net, gas), the graph of the power over the last 24 hours and the gas per hour. The meter reports the gas reading once an hour, so gas shows up about an hour later.",
            "With your tariffs filled in: the <b>costs today</b>.",
            "<b>Looking back per day:</b> the previous/next day buttons, the date picker or a swipe. You then also see the peak import and export and the average power. <b>Now</b> takes you back.",
            "Hold your finger or mouse on a point in a graph to see its value. This works in all graphs.",
        ],
    )

    h3("Historie", "History")
    items(
        [
            "Kies <b>Dag</b>, <b>Week</b>, <b>Maand</b> of <b>Jaar</b>. Blader met de pijlen, kies een datum of swipe over de grafiek; tik op een staaf om in te zoomen.",
            "Afname, teruglevering, netto en gas, met het verschil met de vorige periode.",
            "Met tarieven ook de kosten, uitgesplitst onder <b>Details</b>, met een verwachting voor deze maand of dit jaar.",
            "<b>Geschat</b> betekent dat er meterdata ontbreekt en het verbruik over die periode is verdeeld; <b>onvolledig</b> dat niet alles bekend is.",
        ],
        [
            "Choose <b>Day</b>, <b>Week</b>, <b>Month</b> or <b>Year</b>. Browse with the arrows, pick a date or swipe over the graph; tap a bar to zoom in.",
            "Import, export, net and gas, with the difference from the previous period.",
            "With tariffs also the costs, broken down under <b>Details</b>, with an expected amount for this month or year.",
            "<b>Estimated</b> means meter data is missing and the use is spread over that period; <b>incomplete</b> means not everything is known.",
        ],
    )

    h3("Tarieven en kosten", "Tariffs and costs")
    p("Ga naar <b>Instellingen → Tarieven</b>.", "Go to <b>Settings → Tariffs</b>.")
    items(
        [
            "Vul de tarieven van je contract in: stroom enkel, dubbel of dynamisch; gas vast of dynamisch; en de vaste kosten. De velden volgen je factuur en jaarafrekening.",
            "Met <b>Presets</b> kies je je leverancier en netbeheerder. Controleer de bedragen altijd met je eigen contract.",
            "Verandert je tarief, voeg dan een <b>periode</b> toe vanaf de ingangsdatum.",
            "Met <b>Vergelijken met</b> voeg je een tweede contract toe, bijvoorbeeld dynamisch, en zie je wat je daarmee had betaald.",
            "Onder <b>Eerdere versies</b> zet je oude tarieven terug of verwijder je ze.",
        ],
        [
            "Enter the tariffs of your contract: electricity single, double or dynamic; gas fixed or dynamic; and the fixed costs. The fields follow your invoice and annual statement.",
            "With <b>Presets</b> you pick your supplier and grid operator. Always check the amounts against your own contract.",
            "When your tariff changes, add a <b>period</b> from the start date.",
            "With <b>Compare with</b> you add a second contract, for example a dynamic one, and see what you would have paid with it.",
            "Under <b>Earlier versions</b> you restore or delete old tariffs.",
        ],
    )

    h3("Analyse", "Analyse")
    p(
        "Onder <b>Analyse</b> staan de onderdelen hieronder. Niet nodig? Zet <b>Instellingen → Analyse tonen</b> uit. De uitkomsten zijn berekeningen en schattingen op je eigen meetgegevens; hoe langer de kit meet, hoe meer je ziet.",
        "<b>Analyse</b> holds the parts below. Do not need it? Turn off <b>Settings → Show Analyse</b>. The results are calculations and estimates based on your own readings; the longer the kit measures, the more you see.",
    )
    o.append("<h4>" + t("Energieprofiel huishouden", "Household energy profile") + "</h4>")
    items(
        [
            "Woningtype, woonoppervlak, bouwjaar, bewoners, verwarming en warm water, en de eerste twee cijfers van je postcode (of zelf een weerstation).",
            "Blokken voor zonnepanelen, elektrische auto en thuisbatterij; zet alleen aan wat je hebt.",
            "<b>Woningprofiel anoniem delen</b> is nodig om jezelf met vergelijkbare woningen te vergelijken. Uitzetten verwijdert het gedeelde profiel van de server.",
        ],
        [
            "Home type, floor area, construction year, residents, heating and hot water, and the first two digits of your postcode (or a weather station of your choice).",
            "Blocks for solar panels, electric car and home battery; switch on only what you have.",
            "<b>Share home profile anonymously</b> is needed to compare yourself with similar homes. Switching it off removes the shared profile from the server.",
        ],
    )
    o.append("<h4>" + t("Elektriciteit", "Electricity") + "</h4>")
    items(
        [
            "Basisverbruik (sluipverbruik ’s nachts), dagprofiel voor werkdag, weekend en feestdag, verloop per maand met verwachting.",
            "Terugleveren en geschat eigen verbruik, pieken en uren boven een zelfgekozen vermogen, en de kosten per uur (met tarieven).",
            "Vergelijking met CBS-cijfers en andere huishoudens met een meterkit (vanaf 300 meetdagen en 500 kWh afname).",
        ],
        [
            "Base load (standby use at night), day profile for weekday, weekend and holiday, trend per month with a forecast.",
            "Feed-in and estimated self-consumption, peaks and hours above a power you choose, and the costs per hour (with tariffs).",
            "Comparison with CBS figures and other households with a meter kit (from 300 measured days and 500 kWh of import).",
        ],
    )
    o.append("<h4>" + t("Thuisbatterij", "Home battery") + "</h4>")
    items(
        [
            "Simuleert een batterij op je eigen gegevens: vul capaciteit, prijs, vermogen en rendement in (de i-knop legt elk veld uit).",
            "Vier strategieën (zelfverbruik, handelen, goedkoop inkopen, prijsbewust), met en zonder salderen; opbrengst en terugverdientijd met uitleg, per maand, per jaar en per capaciteit.",
            "Voor een terugverdientijd zijn minstens 300 dagen met verbruik en prijzen nodig.",
        ],
        [
            "Simulates a battery on your own data: enter capacity, price, power and efficiency (the i button explains each field).",
            "Four strategies (self-consumption, trading, cheap buying, price-aware), with and without net metering; yield and payback with an explanation, per month, per year and per capacity.",
            "A payback time needs at least 300 days with usage and prices.",
        ],
    )
    o.append("<h4>" + t("Zonnepanelen", "Solar panels") + "</h4>")
    items(
        [
            "Simuleert geplande panelen: aantal, vermogen, richting, hellingshoek, schaduw en prijs, eventueel met een batterij.",
            "Rekent met de gemeten zonnestraling van een KNMI-station of een standaardprofiel en toont opwek, eigen verbruik, teruglevering, opbrengst en terugverdientijd.",
        ],
        [
            "Simulates planned panels: number, power, direction, tilt, shading and price, optionally with a battery.",
            "Uses the measured solar radiation of a KNMI station or a standard profile and shows production, self-consumption, feed-in, yield and payback.",
        ],
    )
    o.append("<h4>" + t("Gas (alleen met gas)", "Gas (only with gas)") + "</h4>")
    items(
        [
            "Verbruik vergeleken met het weer: stooklijn, verbruik per graaddag, basisverbruik, prognose van het jaarverbruik en verbruik over de dag.",
            "Jaren per kalenderjaar, contractjaar of stookjaar; met je verwachte jaarverbruik een prognose van de eindafrekening.",
            "Vergelijking met CBS-cijfers en vergelijkbare woningen. Bij stadsverwarming of een volledige warmtepomp is er geen gasvergelijking.",
        ],
        [
            "Use compared with the weather: heating line, use per degree day, base load, forecast of the annual use and use over the day.",
            "Years by calendar year, contract year or heating season; with your expected annual use a forecast of the settlement.",
            "Comparison with CBS figures and similar homes. With district heating or a full heat pump there is no gas comparison.",
        ],
    )

    h3("Loggings", "Logs")
    p(
        "Voor kits die een logboek sturen: de meldingen van je kit, te filteren op niveau en periode (maximaal 30 dagen), live bijgewerkt. Op een telefoon open je ze via <b>Instellingen</b>. Handig als er iets niet werkt.",
        "For kits that send an event log: the messages of your kit, filtered by level and period (at most 30 days), updating live. On a phone you open them from <b>Settings</b>. Useful when something does not work.",
    )

    h3("Instellingen", "Settings")
    o.append(
        table(
            t(["Onderdeel", "Wat je er doet"], ["Section", "What you do there"]),
            [
                [t("<b>Meter</b>", "<b>Meter</b>"), t("Je EMON ID, de versie van je kit en de naam van je meter; <b>Verwijderen</b> wist het van dit apparaat.", "Your EMON ID, the version of your kit and the name of your meter; <b>Remove</b> clears it from this device.")],
                [t("<b>Mijn EMON’s</b>", "<b>My EMONs</b>"), t("Met <b>EMON toevoegen</b> voeg je tot 10 meters toe; wissel, hernoem of verwijder ze. Op een breed scherm wissel je ook bovenin.", "With <b>Add EMON</b> you add up to 10 meters; switch, rename or remove them. On a wide screen you can also switch at the top.")],
                [t("<b>Meterinformatie</b>", "<b>Meter information</b>"), t("Wat je meter meet en wanneer de laatste meting binnenkwam.", "What your meter measures and when the last reading arrived.")],
                [t("<b>Kosten</b> en <b>Analyse</b>", "<b>Costs</b> and <b>Analyse</b>"), t("Tarieven invullen; Analyse aan- of uitzetten.", "Enter tariffs; switch Analyse on or off.")],
                [t("<b>Weergave</b>", "<b>Display</b>"), t("Thema (systeem, licht, donker), taal (systeem, Nederlands, Engels) en feestversiering.", "Theme (system, light, dark), language (system, Dutch, English) and holiday decorations.")],
                [t("<b>Over</b>", "<b>About</b>"), t("Versie, <b>Wat is er nieuw</b>, informatie over de meterkit, licenties en het aantal actieve gebruikers en kits.", "Version, <b>Release notes</b>, information about the meter kit, licences and the number of active users and kits.")],
            ],
        )
    )
    p(
        "Rond feestdagen en bijzondere dagen staat er versiering in de titelbalk; tik erop voor uitleg.",
        "Around holidays and special days there are decorations in the title bar; tap them for an explanation.",
    )
    p(
        "Naam, tarieven en instellingen van een meter staan op de server en gelden op al je apparaten. Thema, taal en je lijst met EMON’s blijven op het apparaat zelf.",
        "The name, tariffs and settings of a meter are stored on the server and apply on all your devices. Theme, language and your list of EMONs stay on the device itself.",
    )


def trouble_rows():
    return [
                [
                    t("Led blijft uit", "LED stays off"),
                    t(
                        "Kabel of adapter; staat de LOLIN goed (USB links, niet één pin verschoven)? Diodes D1, D2, D4 en richting van C1; lassen van U3.",
                        "Cable or adapter; is the LOLIN seated correctly (USB left, not shifted by one pin)? Diodes D1, D2, D4 and direction of C1; joints of U3.",
                    ),
                ],
                [
                    t("Iets wordt heet of ruikt", "Something gets hot or smells"),
                    t(
                        "<b>Direct stroom eraf.</b> Controleer C1, diodes, Q1 en U3 op richting en bruggen.",
                        "<b>Remove power at once.</b> Check C1, diodes, Q1 and U3 for direction and bridges.",
                    ),
                ],
                [
                    t("Kit start steeds opnieuw", "Kit keeps restarting"),
                    t(
                        "Te weinig stroom van de meter: sluit de USB-adapter erbij aan. Controleer C1 en R1.",
                        "Too little power from the meter: add the USB adapter. Check C1 and R1.",
                    ),
                ],
                [
                    t(
                        "Netwerk MNEXT EMON Config niet zichtbaar",
                        "Network MNEXT EMON Config not visible",
                    ),
                    t(
                        "Is de led blauw? Ga dicht bij de kit staan, herstart; anders opnieuw flashen.",
                        "Is the LED blue? Stand close to the kit and restart; otherwise flash again.",
                    ),
                ],
                [
                    t("Geen meetberichten", "No readings"),
                    t(
                        "Kabel in J1 (niet J2); P1-poort actief; D3 en R3; zoek de meter via de pagina van de kit.",
                        "Cable in J1 (not J2); P1 port active; D3 and R3; search for the meter on the kit's page.",
                    ),
                ],
                [
                    t("p1-meter.local opent niet", "p1-meter.local does not open"),
                    t(
                        "Zelfde netwerk (geen gastnetwerk, mobiele data uit)? Gebruik anders het IP-adres uit je router.",
                        "Same network (no guest network, mobile data off)? Otherwise use the IP address from your router.",
                    ),
                ],
                [
                    t("Wachtwoord van de pagina vergeten", "Password of the page forgotten"),
                    t("Fabrieksreset: knop 9 5 seconden, terwijl de kit aan staat.", "Factory reset: button 9 for 5 seconds while the kit is running."),
                ],
                [
                    t("Zendvermogen ‘limited’", "Transmit power ‘limited’"),
                    t(
                        "De voeding was te zwak: sluit een USB-adapter aan en klik <b>Save TX power</b>.",
                        "The supply was too weak: connect a USB adapter and click <b>Save TX power</b>.",
                    ),
                ],
                [
                    t("App: ‘geen recente data’", "App: ‘no recent data’"),
                    t(
                        "Heeft de kit stroom en wifi? Rode flitsen = geen server. Haal de stroom even los.",
                        "Does the kit have power and WiFi? Red flashes = no server. Unplug it briefly.",
                    ),
                ],
    ]


def ch_trouble(o, n, rows):
    o.append(h1(next(n)))
    o.append(table(t(["Probleem", "Controleer"], ["Problem", "Check"]), rows))


def body(kind):
    o = [cover(kind)]
    rows = trouble_rows()
    if kind == "build":
        o.append(
            box(
                "info",
                t(
                    "De kit leest de <b>P1-poort</b> van je slimme meter uit en stuurt de meetwaarden via wifi naar een server. Reken op ongeveer <b>2 tot 3 uur</b> bouwen; voorkennis van elektronica is niet nodig. Is de kit klaar, ga dan verder met de <b>Installatiehandleiding</b>.",
                    "The kit reads the <b>P1 port</b> of your smart meter and sends the readings over WiFi to a server. Allow about <b>2 to 3 hours</b> to build it; no knowledge of electronics is needed. When the kit is built, continue with the <b>Installation manual</b>.",
                ),
            )
        )
        chapters = t(
            ["Veiligheid en gereedschap", "De onderdelen herkennen", "Solderen leren", "De print en de regels", "Opbouwen, stap voor stap", "Headers op de LOLIN solderen", "Eindcontrole", "Problemen oplossen"],
            ["Safety and tools", "Recognising the parts", "Learning to solder", "The board and the rules", "Assembly, step by step", "Soldering the headers on the LOLIN", "Final inspection", "Troubleshooting"],
        )
        steps = [ch_safety, ch_parts, ch_solder, ch_rules, ch_assembly, ch_headers, ch_inspection]
        rows = rows[:3]
    else:
        o.append(
            box(
                "info",
                t(
                    "<b>Nodig:</b> de gebouwde kit (zie de Bouwhandleiding), een computer met Chrome of Edge, een USB-C-<b>datakabel</b>, een USB-adapter, een wifi-netwerk van 2,4 GHz en een slimme meter met P1-poort. De kit werkt op 5 volt: <b>open nooit de meterkast of de meter</b>.",
                    "<b>You need:</b> the built kit (see the Build manual), a computer with Chrome or Edge, a USB-C <b>data</b> cable, a USB adapter, a 2.4 GHz WiFi network and a smart meter with a P1 port. The kit runs on 5 volts: <b>never open the fuse box or the meter</b>.",
                ),
            )
        )
        chapters = t(
            ["De LOLIN flashen", "Inbedrijfname", "De webpagina van de kit", "De app (progressive web app)", "Problemen oplossen"],
            ["Flashing the LOLIN", "Commissioning", "The kit's web page", "The app (progressive web app)", "Troubleshooting"],
        )
        steps = [ch_flashing, ch_commissioning, ch_web, ch_app]
        rows = rows[2:]
    o.append('<ol class="toc">' + "".join(f"<li>{c}</li>" for c in chapters) + "</ol>")
    n = iter(f"{i}. {c}" for i, c in enumerate(chapters, 1))
    for step_ in steps:
        step_(o, n)
    if kind == "build":
        o.append(
            box(
                "info",
                t(
                    "<b>Klaar met solderen?</b> Ga verder met de <b>Installatiehandleiding</b>. Zet de LOLIN nog niet op de print: eerst flashen.",
                    "<b>Done soldering?</b> Continue with the <b>Installation manual</b>. Do not put the LOLIN on the board yet: flash it first.",
                ),
            )
        )
    ch_trouble(o, n, rows)
    o.append(
        f"<p class='small'>{t('Meer techniek (schema, onderdelenlijst, metingen): het hardwaredocument van de SmartMeter v3.1.1 op https://github.com/AvansETI/p1-meter-v3', 'More technical details (schematic, parts list, measurements): the SmartMeter v3.1.1 hardware document at https://github.com/AvansETI/p1-meter-v3')}</p>"
    )
    o.append(closing())
    return "".join(o)

CSS = """
@font-face { font-family: "Nunito"; src: url(FONT) format("woff2"); font-weight: 200 1000; }
@page { size: A4; margin: 15mm 14mm; @bottom-left { content: "MNEXT · TITLE"; font: 8pt 'Nunito', sans-serif; color: #047563; } @bottom-right { content: counter(page); font: 8pt 'Nunito', sans-serif; color: #293d66; } }
body { font-family: 'Nunito', 'DejaVu Sans', sans-serif; font-size: 10.5pt; line-height: 1.45; color: #222c3b; margin: 0; -webkit-print-color-adjust: exact; print-color-adjust: exact; }
.topbar { background: #222c3b; color: #fff; font-size: 9pt; padding: 5px 12px; }
.brand { padding: 5mm 0 4mm; } .brand img { height: 19mm; display: block; }
.hero { height: 36mm; background: #293d66 center / cover no-repeat; }
.band { background: #047563; color: #fff; padding: 7mm 8mm 8mm; margin-bottom: 5mm; }
.band h1 { font-size: 27pt; font-weight: 300; line-height: 1.15; margin: 0 0 3mm; } .band p { font-size: 13pt; font-weight: 300; margin: 0; }
.small { font-size: 8.5pt; }
h2.chapter { page-break-before: always; font-size: 19pt; font-weight: 300; color: #fff; background: #047563; padding: 7px 14px; margin: 0 0 4mm; }
h3 { font-size: 13pt; font-weight: 700; color: #293d66; margin: 13px 0 5px; page-break-after: avoid; }
a { color: #047563; }
svg { display: block; margin: 6px auto; page-break-inside: avoid; }
ul, ol { padding-left: 20px; } li { margin-bottom: 4px; page-break-inside: avoid; }
.toc { font-size: 12pt; color: #293d66; columns: 2; } .toc li::marker { color: #047563; font-weight: 700; }
.box { border-radius: 10px; padding: 8px 13px; margin: 8px 0; page-break-inside: avoid; }
.info { background: #eff3f2; border-left: 5px solid #1cab7d; } .warn { background: #fff3cd; color: #5c4400; border-left: 5px solid #e0a800; }
.grid { display: grid; grid-template-columns: 1fr 1fr 1fr; gap: 6px; }
.card { border: 1px solid #d5dedb; border-radius: 8px; padding: 5px 9px 8px; font-size: 9pt; page-break-inside: avoid; }
.card svg { height: 76px !important; margin: 0 auto 3px; }
.four { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; page-break-inside: avoid; font-size: 9.5pt; } .four svg { width: 70% !important; }
.step { page-break-inside: avoid; border-bottom: 1px solid #d5dedb; margin-bottom: 8px; }
.check { margin: 4px 0 10px; }
.scr { display: grid; grid-template-columns: 56mm 1fr; gap: 5mm; align-items: start; margin: 8px 0; page-break-inside: avoid; font-size: 9.3pt; }
.scr img { width: 100%; border: 1px solid #d5dedb; border-radius: 8px; }
.scr p { margin: 0 0 6px; } h4 { margin: 0 0 3px; font-size: 11pt; color: #047563; }
dl { margin: 0 0 8px; } dt { font-weight: 700; color: #293d66; } dd { margin: 0 0 4px; }
table { border-collapse: collapse; width: 100%; margin: 6px 0; font-size: 9.5pt; page-break-inside: avoid; }
th { background: #eff3f2; color: #293d66; text-align: left; } th, td { border: 1px solid #d5dedb; padding: 4px 7px; vertical-align: top; }
.dot { display: inline-block; width: 11px; height: 11px; border-radius: 50%; border: 1px solid #888; margin-right: 6px; }
.cap { font-size: 8.6pt; color: #555; } .center { text-align: center; }
.write { font-size: 14pt; border: 2px dashed #047563; border-radius: 10px; padding: 10px; text-align: center; margin: 8px 0; page-break-inside: avoid; }
code { white-space: nowrap; font-family: 'DejaVu Sans Mono', monospace; font-size: 8.8pt; background: #eff3f2; }
.closing { border-top: 1px solid #d5dedb; margin-top: 8mm; padding-top: 5mm; font-size: 9pt; color: #293d66; page-break-inside: avoid; }
.closing .cols { display: grid; grid-template-columns: 26mm 1fr 1fr 1fr; gap: 4mm; } .closing .logo { width: 24mm; }
.powered { display: flex; align-items: center; gap: 6mm; border-top: 1px solid #d5dedb; margin-top: 4mm; padding-top: 4mm; }
.powered img { height: 9mm; filter: invert(1); opacity: .7; }
"""


def chrome():
    if os.environ.get("CHROME"):
        return os.environ["CHROME"]
    found = sorted(
        glob.glob(
            os.path.expanduser(
                "~/.cache/ms-playwright/chromium_headless_shell-*/chrome-headless-shell-linux64/chrome-headless-shell"
            )
        )
    )
    if not found:
        raise SystemExit("no headless Chromium found; set CHROME")
    return found[-1]


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    out_dir = os.path.abspath(
        sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..")
    )
    font = asset("fonts/nunito-latin.woff2", "font/woff2")
    with tempfile.TemporaryDirectory() as tmp:
        for kind, names in MANUALS.items():
            for LANG, name in zip(("nl", "en"), names):
                src = os.path.join(tmp, name + ".html")
                css = CSS.replace("FONT", font).replace("TITLE", title(kind))
                with open(src, "w", encoding="utf-8") as f:
                    f.write(
                        f'<!doctype html><html lang="{LANG}"><head><meta charset="utf-8"><title>{title(kind)}</title><style>{css}</style></head><body>{body(kind)}</body></html>'
                    )
                out = os.path.join(out_dir, name + ".pdf")
                subprocess.run(
                    [chrome(), "--no-sandbox", "--no-pdf-header-footer", f"--print-to-pdf={out}", f"file://{src}"],
                    check=True,
                    capture_output=True,
                )
                print("wrote", out)
