"""Draws the SmartMeter v3.1.1 schematic as SVG (no external libraries). Used by build_docs.py.

Style: five panels, nets that leave a panel are drawn as labelled flags (same name = same net)."""

W, H = 1060, 612


class Svg:
    def __init__(self):
        self.e = []

    def line(self, x1, y1, x2, y2, w=1.6, c="#1a1a1a"):
        self.e.append(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{c}" stroke-width="{w}" stroke-linecap="round"/>')

    def poly(self, pts, fill="none", w=1.6):
        p = " ".join(f"{x},{y}" for x, y in pts)
        self.e.append(f'<polygon points="{p}" fill="{fill}" stroke="#1a1a1a" stroke-width="{w}" stroke-linejoin="round"/>')

    def rect(self, x, y, w, h, fill="#fff", sw=1.6, c="#1a1a1a"):
        self.e.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="{fill}" stroke="{c}" stroke-width="{sw}"/>')

    def text(self, x, y, s, size=11, anchor="middle", bold=False, c="#1a1a1a"):
        b = ' font-weight="bold"' if bold else ""
        self.e.append(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" font-family="DejaVu Sans, Arial, sans-serif" fill="{c}"{b}>{s}</text>')

    def dot(self, x, y):
        self.e.append(f'<circle cx="{x}" cy="{y}" r="3.3" fill="#1a1a1a"/>')

    def wire(self, *pts):
        for (a, b), (c, d) in zip(pts, pts[1:]):
            self.line(a, b, c, d)

    def panel(self, x, y, w, h, title):
        self.e.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="none" stroke="#b8c4d6" stroke-width="1" stroke-dasharray="5 4" rx="6"/>')
        self.text(x + 8, y + 16, title, 12, "start", True, "#3d5a80")

    def flag(self, x, y, name, side="r"):
        """Net flag: wire end at (x, y); label on the 'r'ight or 'l'eft."""
        if side == "r":
            self.text(x + 6, y + 4, name, 11, "start", True, "#0b5394")
        else:
            self.text(x - 6, y + 4, name, 11, "end", True, "#0b5394")

    def gnd(self, x, y):
        self.line(x, y, x, y + 5); self.line(x - 9, y + 5, x + 9, y + 5); self.line(x - 5, y + 9, x + 5, y + 9); self.line(x - 2, y + 13, x + 2, y + 13)

    # --- symbols (leads are part of the symbol)
    def resistor(self, x, y, ref, val, vertical=False):
        if vertical:
            self.line(x, y - 30, x, y - 12); self.line(x, y + 12, x, y + 30); self.rect(x - 6, y - 12, 12, 24)
            self.text(x + 12, y - 1, ref, 11, "start", True); self.text(x + 12, y + 12, val, 10, "start")
        else:
            self.line(x - 30, y, x - 12, y); self.line(x + 12, y, x + 30, y); self.rect(x - 12, y - 6, 24, 12)
            self.text(x, y - 12, ref, 11, bold=True); self.text(x, y + 21, val, 10)

    def diode(self, x, y, ref, val, flip=False):  # anode left, cathode right (flip: cathode left)
        k = -1 if flip else 1
        self.line(x - 30, y, x - 8, y); self.line(x + 8, y, x + 30, y)
        self.poly([(x - 8 * k, y - 8), (x - 8 * k, y + 8), (x + 8 * k, y)], fill="#fff"); self.line(x + 8 * k, y - 8, x + 8 * k, y + 8)
        self.text(x, y - 14, ref, 11, bold=True); self.text(x, y + 25, val, 10)

    def cap(self, x, y, ref, val, polar=False):
        self.line(x, y - 30, x, y - 4); self.line(x, y + 4, x, y + 30)
        self.line(x - 10, y - 4, x + 10, y - 4); self.line(x - 10, y + 4, x + 10, y + 4)
        if polar:
            self.text(x - 17, y - 8, "+", 12, bold=True)
        self.text(x + 16, y - 1, ref, 11, "start", True); self.text(x + 16, y + 12, val, 10, "start")

    def pnp(self, cx, cy, ref, val, flip=False):
        s = -1 if flip else 1
        self.line(cx - 8 * s, cy - 14, cx - 8 * s, cy + 14, 2.6)
        self.line(cx - 30 * s, cy, cx - 8 * s, cy)
        self.line(cx - 8 * s, cy - 6, cx + 14 * s, cy - 18); self.line(cx + 14 * s, cy - 18, cx + 14 * s, cy - 30)
        self.line(cx - 8 * s, cy + 6, cx + 14 * s, cy + 18); self.line(cx + 14 * s, cy + 18, cx + 14 * s, cy + 30)
        self.poly([(cx - 8 * s, cy - 6), (cx - 8 * s + 10 * s, cy - 6 - 1), (cx - 8 * s + 5 * s, cy - 6 - 9)], fill="#1a1a1a")
        ax = cx + 22 * s
        self.text(ax, cy - 2, ref, 11, "start" if not flip else "end", True)
        self.text(ax, cy + 11, val, 10, "start" if not flip else "end")
        return dict(B=(cx - 30 * s, cy), E=(cx + 14 * s, cy - 30), C=(cx + 14 * s, cy + 30))

    def box(self, x, y, w, h, title, sub=""):
        self.rect(x, y, w, h, fill="#f4f7fb")
        self.text(x + w / 2, y + 16, title, 12, bold=True)
        if sub:
            self.text(x + w / 2, y + 30, sub, 10)

    def render(self):
        W_, H_ = getattr(self, "W", W), getattr(self, "H", H)
        return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W_} {H_}" width="100%"><rect width="{W_}" height="{H_}" fill="#fff"/>'
                + "".join(self.e) + "</svg>")


def schematic(t=None):
    t = t or {}
    g = lambda k, d: t.get(k, d)
    s = Svg()
    # ======================================= panel 1: input and current limiter
    s.panel(10, 10, 520, 340, g("p1", "1  Meter input and current limiter (160-230 mA)"))
    s.text(26, 80, "P1_5V", 11, "start", True, "#0b5394"); s.text(26, 108, g("j15v", "J1/J2 pin 1"), 9.5, "start"); s.wire((26, 90), (80, 90))
    s.diode(110, 90, "D1", "1N5817"); s.wire((140, 90), (170, 90)); s.dot(170, 90); s.flag(160, 78, "A", "l")
    s.resistor(230, 90, "R1", "3.3 Ω 0.6 W"); s.wire((170, 90), (200, 90)); s.dot(290, 90); s.flag(300, 80, "E")
    s.wire((260, 90), (290, 90))
    q1 = s.pnp(350, 125, "Q1", "BD140-16"); s.wire((290, 90), (364, 90), q1["E"])
    q2 = s.pnp(230, 190, "Q2", "BC557B", flip=True)
    s.wire((170, 90), (170, 160), q2["E"]); s.wire(q2["B"], (290, 190), (290, 90))
    s.wire(q1["B"], (305, 125), (305, 250)); s.dot(305, 250); s.flag(311, 248, "BASE")
    s.wire(q2["C"], (q2["C"][0], 250), (305, 250))
    s.resistor(305, 280, "R2", "560 Ω", vertical=True); s.gnd(305, 310)
    s.wire(q1["C"], (q1["C"][0], 190), (470, 190)); s.dot(400, 190); s.flag(470, 190, "B")
    s.wire((400, 190), (400, 205)); s.cap(400, 235, "C1", "10000 µF 10 V", polar=True); s.gnd(400, 265)
    s.text(270, 338, g("note1", "Q2 senses the voltage over R1 and takes the base current away from Q1 (limit ≈ Vbe / R1)"), 9.5, "middle", c="#555")
    # ======================================= panel 2: ESP supply
    s.panel(540, 10, 510, 190, g("p2", "2  Supply of the ESP: own LDO on the 3V3 pin"))
    s.text(560, 100, "B", 11, "start", True, "#0b5394"); s.wire((574, 110), (620, 110)); s.wire((560, 110), (574, 110))
    s.box(620, 60, 100, 90, "U3", "MCP1825S-3.3"); s.text(626, 114, "VIN", 10, "start"); s.text(714, 114, "VOUT", 10, "end"); s.text(670, 144, "GND", 10)
    s.wire((670, 150), (670, 158)); s.gnd(670, 158)
    s.wire((720, 110), (850, 110)); s.dot(780, 110); s.flag(856, 110, "3V3")
    s.wire((780, 110), (780, 125)); s.cap(780, 155, "C2", "1 µF"); s.gnd(780, 185)
    s.text(960, 150, g("note2", "U3 takes C1 (B) down to 3.3 V"), 9.5, "middle", c="#555")
    # ======================================= panel 3: LOLIN
    s.panel(540, 210, 510, 160, g("p3", "3  LOLIN C3 Mini v2.1 on two 1x8 sockets"))
    s.box(740, 240, 290, 126, "U1  LOLIN C3 Mini", g("u1sub", "ESP32-C3 · ME6211C33 (USB) · WS2812B (IO7)"))
    for y, n, net in ((278, "3V3 pin", "3V3"), (296, "EN", "EN"), (314, "IO10 (P1 RX)", "RX"), (332, "5V pin (VBUS)", "VBUS"), (350, "GND", "GND")):
        s.text(746, y + 4, n, 10, "start"); s.wire((716, y), (740, y)); s.flag(712, y, net, "l")
    # ======================================= panel 4: Data Request
    s.panel(10, 360, 520, 230, g("p4", "4  Data Request (J1/J2 pin 2): from the meter or from USB"))
    s.text(26, 440, "A", 11, "start", True, "#0b5394"); s.wire((26, 450), (80, 450)); s.diode(110, 450, "D4", "1N5817"); s.wire((140, 450), (240, 450))
    s.text(26, 520, "VBUS", 11, "start", True, "#0b5394"); s.wire((26, 530), (80, 530)); s.diode(110, 530, "D2", "1N5817"); s.wire((140, 530), (200, 530), (200, 450))
    s.dot(200, 450); s.flag(246, 450, "REQ  →  J1/J2 pin 2")
    s.text(270, 580, g("note4", "REQ = A − 0.2 V (meter) or VBUS − 0.2 V (USB): 4.0-5.5 V, 4-10 mA (DSMR)"), 9.5, "middle", c="#555")
    # ======================================= panel 5: supervisor and data line
    s.panel(540, 380, 510, 220, g("p5", "5  Supervisor and P1 data line"))
    s.text(556, 462, "3V3", 11, "start", True, "#0b5394"); s.wire((556, 472), (610, 472))
    s.box(610, 425, 100, 80, "U2", "MCP100-300"); s.text(616, 476, "VDD", 10, "start"); s.text(704, 476, "RST", 10, "end"); s.text(660, 500, "GND", 10)
    s.wire((660, 505), (660, 514)); s.gnd(660, 514); s.wire((710, 472), (770, 472)); s.flag(776, 472, "EN")
    s.text(790, 430, "3V3", 11, "start", True, "#0b5394"); s.wire((850, 430), (850, 440)); s.resistor(850, 470, "R3", "2.2 kΩ", vertical=True)
    s.wire((850, 500), (850, 520)); s.dot(850, 520); s.wire((850, 520), (950, 520)); s.flag(956, 520, "RX")
    s.wire((850, 520), (850, 555)); s.diode(880, 555, "D3", "1N5817"); s.wire((910, 555), (950, 555)); s.flag(956, 555, "DATA")
    s.text(790, 596, g("note5", "DATA = J1/J2 pin 5, open collector, inverted"), 9.5, "start", c="#555")
    return s



def total_schematic(t=None):
    """One connected drawing of the whole circuit (no net flags): all panels joined by wires."""
    t = t or {}
    g = lambda k, d: t.get(k, d)
    s = Svg()
    s.W, s.H = 1200, 600
    lab = lambda x, y, n, a="start": s.text(x, y, n, 11, a, True, "#0b5394")
    # connector
    s.box(20, 70, 90, 480, "J1 / J2"); s.text(65, 540, g("jsub", "RJ12 in parallel"), 9, "middle")
    for y, n in ((100, "1  +5V"), (430, "5  Data"), (495, "2  Request"), (525, "3, 6  GND")):
        s.text(26, y + 4, n, 10, "start"); s.line(110, y, 140 if y != 525 else 130, y)
    s.gnd(130, 525)
    # limiter
    s.wire((110, 100), (140, 100)); s.diode(170, 100, "D1", "1N5817"); s.wire((200, 100), (240, 100)); s.dot(240, 100); lab(232, 88, "A", "end")
    s.resistor(310, 100, "R1", "3.3 Ω 0.6 W"); s.wire((240, 100), (280, 100)); s.dot(370, 100); lab(376, 90, "E"); s.wire((340, 100), (370, 100))
    q1 = s.pnp(440, 135, "Q1", "BD140-16"); s.wire((370, 100), (454, 100), q1["E"])
    q2 = s.pnp(300, 200, "", "", flip=True); s.text(294, 262, "Q2", 11, "start", True); s.text(294, 275, "BC557B", 10, "start")
    s.wire((240, 100), (240, 170), q2["E"]); s.wire(q2["B"], (370, 200), (370, 100))
    s.wire(q1["B"], (385, 135), (385, 290)); s.dot(385, 290); lab(391, 288, "BASE")
    s.wire(q2["C"], (q2["C"][0], 290), (385, 290))
    s.resistor(385, 322, "R2", "560 Ω", vertical=True); s.gnd(385, 352)
    # B rail, C1, U3
    s.wire(q1["C"], (q1["C"][0], 200), (620, 200)); s.dot(520, 200); lab(470, 192, "B")
    s.wire((520, 200), (520, 215)); s.cap(520, 245, "C1", "10000 µF 10 V", polar=True); s.gnd(520, 275)
    s.box(620, 150, 100, 90, "U3", "MCP1825S-3.3"); s.text(626, 204, "VIN", 10, "start"); s.text(714, 204, "VOUT", 10, "end"); s.text(670, 234, "GND", 10)
    s.wire((670, 240), (670, 248)); s.gnd(670, 248)
    s.wire((720, 200), (900, 200)); s.dot(780, 200); s.dot(730, 200); s.dot(830, 200); lab(745, 192, "3V3")
    s.wire((780, 200), (780, 215)); s.cap(780, 245, "C2", "1 µF"); s.gnd(780, 275)
    # supervisor
    s.box(740, 40, 100, 70, "U2", "MCP100-300"); s.text(746, 80, "VDD", 10, "start"); s.text(834, 80, "RST", 10, "end"); s.text(790, 106, "GND", 10)
    s.wire((730, 200), (730, 75), (740, 75)); s.wire((790, 110), (790, 118)); s.gnd(790, 118)
    s.wire((840, 75), (870, 75), (870, 150), (900, 150)); lab(876, 140, "EN")
    # LOLIN
    s.box(900, 120, 280, 280, "U1  LOLIN C3 Mini v2.1"); s.text(1040, 388, g("u1sub", "ESP32-C3 · ME6211C33 (USB) · WS2812B (IO7)"), 10, "middle")
    for y, n in ((150, "EN"), (200, "3V3 pin"), (262, "IO10 (P1 RX)"), (312, "5V pin (VBUS)"), (362, "GND")):
        s.text(906, y + 4, n, 10, "start")
    s.wire((900, 362), (885, 362)); s.gnd(885, 362)
    # R3 and D3 (data line)
    s.wire((830, 200), (830, 202)); s.resistor(830, 232, "R3", "2.2 kΩ", vertical=True)
    s.wire((830, 262), (900, 262)); s.dot(830, 262); lab(836, 276, "RX")
    s.wire((830, 262), (830, 340)); s.diode(800, 340, "D3", "1N5817", flip=True)
    s.wire((770, 340), (740, 340), (740, 430), (110, 430)); lab(420, 424, "DATA")
    # Data Request
    s.wire((240, 170), (240, 470)); s.dot(240, 170); s.diode(300, 470, "D4", "1N5817"); s.wire((240, 470), (270, 470))
    s.wire((330, 470), (360, 470), (360, 495)); s.dot(360, 495); s.wire((360, 495), (110, 495)); lab(200, 489, "REQ")
    s.diode(440, 520, "D2", "1N5817", flip=True); s.wire((410, 520), (360, 520), (360, 495))
    s.wire((900, 312), (860, 312), (860, 520), (470, 520)); lab(866, 508, "VBUS")
    s.text(600, 580, g("tnote", "All nets of the panel schematics joined: A, E, BASE, B, 3V3, EN, RX, DATA, REQ, VBUS, GND"), 9.5, "middle", c="#555")
    return s


if __name__ == "__main__":
    open("/tmp/schematic.svg", "w").write(schematic().render()); open("/tmp/total.svg", "w").write(total_schematic().render())
