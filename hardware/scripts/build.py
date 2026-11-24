"""Builds the SmartMeter v3 (ESP32-C3) PCB: placement, a simple 2-layer grid router, GND pours.

Outline, mounting holes, RJ12 positions and the module position are taken from SmartMeter rev 2.1
so the board fits the same use and the LOLIN C3 Mini sits where the WeMos D1 mini was.
Run with the system python and the KiCad 7 environment (env.sh).
"""
import heapq
import math
import os
import sys

import numpy as np
import pcbnew
from scipy import ndimage

OUT = sys.argv[1]
FPLIB = os.environ["KICAD7_FOOTPRINT_DIR"]
MM = pcbnew.FromMM


def V(x, y):
    return pcbnew.VECTOR2I(MM(x), MM(y))


board = pcbnew.BOARD()
board.SetCopperLayerCount(2)
ds = board.GetDesignSettings()
ds.m_TrackMinWidth = MM(0.25)
ds.m_MinClearance = MM(0.2)
ds.m_ViasMinSize = MM(0.6)
ds.m_MinThroughDrill = MM(0.3)
ds.m_HoleClearance = MM(0.25)
ds.m_CopperEdgeClearance = MM(0.4)
ds.SetCustomTrackWidth(MM(0.3))

# ---------------------------------------------------------------- outline (rev 2.1)
X0, Y0, X1, Y1 = 97.536, 29.464, 163.83, 76.708
R_CORNER = 0.0
for a, b in (((X0, Y0), (X1, Y0)), ((X1, Y0), (X1, Y1)), ((X1, Y1), (X0, Y1)), ((X0, Y1), (X0, Y0))):
    s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_SEGMENT)
    s.SetLayer(pcbnew.Edge_Cuts)
    s.SetStart(V(*a))
    s.SetEnd(V(*b))
    s.SetWidth(MM(0.1))
    board.Add(s)

# ---------------------------------------------------------------- nets
NET_NAMES = ["GND", "P1_5V", "A", "E", "BASE", "B", "DATA", "RX", "3V3", "EN",
             "LED_R", "LED_G", "LED_B", "LRk", "LGk", "LBk"]
NETS = {}
for n in NET_NAMES:
    ni = pcbnew.NETINFO_ITEM(board, n)
    board.Add(ni)
    NETS[n] = ni

POWER = {"P1_5V": 0.6, "A": 0.6, "E": 0.6, "B": 0.8, "GND": 0.6}
SIGNAL_W = 0.3


def place(lib, name, ref, value, x, y, rot, pads):
    fp = pcbnew.FootprintLoad(f"{FPLIB}/{lib}.pretty", name)
    if fp is None:
        raise SystemExit(f"footprint {lib}:{name} not found")
    fp.SetReference(ref)
    fp.SetValue(value)
    fp.SetPosition(V(x, y))
    fp.SetOrientationDegrees(rot)
    for p in fp.Pads():
        net = pads.get(p.GetNumber())
        if net:
            p.SetNet(NETS[net])
    board.Add(fp)
    return fp


def lolin(x, y, rot):
    """LOLIN C3 Mini v2.1 on two 1x8 sockets; pad numbering as the WeMos D1 mini in rev 2.1."""
    fp = pcbnew.FOOTPRINT(board)
    fp.SetFPID(pcbnew.LIB_ID("SmartMeter", "LOLIN_C3_Mini"))
    names = {1: "VBUS", 2: "GND", 3: "IO6", 4: "IO7", 5: "IO8", 6: "IO10", 7: "RX", 8: "TX",
             9: "EN", 10: "IO3", 11: "IO2", 12: "IO1", 13: "IO0", 14: "IO4", 15: "IO5", 16: "3V3"}
    nets = {1: "B", 2: "GND", 6: "RX", 9: "EN", 10: "LED_R", 12: "LED_G", 13: "LED_B", 16: "3V3"}
    for n in range(1, 17):
        lx = -11.43 if n <= 8 else 11.43
        ly = (-8.89 + (n - 1) * 2.54) if n <= 8 else (8.89 - (n - 9) * 2.54)
        p = pcbnew.PAD(fp)
        p.SetNumber(str(n))
        p.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
        p.SetShape(pcbnew.PAD_SHAPE_RECT if n == 1 else pcbnew.PAD_SHAPE_CIRCLE)
        p.SetSize(V(1.7, 1.7))
        p.SetDrillSize(V(1.0, 1.0))
        p.SetLayerSet(pcbnew.PAD.PTHMask())
        p.SetPosition(V(lx, ly))
        if n in nets:
            p.SetNet(NETS[nets[n]])
        fp.Add(p)
    # Outline of the module (34.2 x 25.6 mm) and labels.
    w, h = 25.6 / 2, 34.2 / 2
    for a, b in (((-w, -h), (w, -h)), ((w, -h), (w, h)), ((w, h), (-w, h)), ((-w, h), (-w, -h))):
        for layer, width in ((pcbnew.F_SilkS, 0.15), (pcbnew.F_CrtYd, 0.05)):
            s = pcbnew.FP_SHAPE(fp, pcbnew.SHAPE_T_SEGMENT)
            s.SetLayer(layer)
            s.SetStart0(V(*a))
            s.SetEnd0(V(*b))
            s.SetWidth(MM(width))
            fp.Add(s)
    fp.SetReference("U1")
    fp.SetValue("LOLIN C3 Mini v2.1")
    fp.Reference().SetPos0(V(0, -3))
    fp.Value().SetPos0(V(0, 3))
    fp.Value().SetLayer(pcbnew.F_SilkS)
    for n in range(1, 17):
        lx = -11.43 if n <= 8 else 11.43
        ly = (-8.89 + (n - 1) * 2.54) if n <= 8 else (8.89 - (n - 9) * 2.54)
        t = pcbnew.FP_TEXT(fp)
        t.SetText(names[n])
        t.SetLayer(pcbnew.F_SilkS)
        t.SetTextSize(V(0.7, 0.7))
        t.SetTextThickness(MM(0.12))
        t.SetPos0(V(lx + (2.2 if n <= 8 else -2.2), ly))
        fp.Add(t)
    usb = pcbnew.FP_TEXT(fp)
    usb.SetText("USB-C")
    usb.SetLayer(pcbnew.F_SilkS)
    usb.SetTextSize(V(1.0, 1.0))
    usb.SetTextThickness(MM(0.15))
    usb.SetPos0(V(0, -h + 1.6))
    fp.Add(usb)
    fp.SetPosition(V(x, y))
    fp.SetOrientationDegrees(rot)
    board.Add(fp)
    return fp


R_LIB, D_LIB, T_LIB = "Resistor_THT", "Diode_THT", "Package_TO_SOT_THT"
R10 = "R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal"
R7 = "R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal"
RV = "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"
DV = "D_DO-35_SOD27_P2.54mm_Vertical_KathodeUp"

for ref, x, y in (("H1", 129.794, 33.02), ("H2", 160.147, 72.898), ("H3", 101.219, 73.025)):
    place("MountingHole", "MountingHole_3.2mm_M3_DIN965_Pad", ref, "M3", x, y, 0, {"1": "GND"})
J = {"1": "P1_5V", "2": "A", "3": "GND", "5": "DATA", "6": "GND"}
place("Connector_RJ", "RJ12_Amphenol_54601-x06_Horizontal", "J1", "RJ12 meter", 107.945, 46.736, 180, J)
place("Connector_RJ", "RJ12_Amphenol_54601-x06_Horizontal", "J2", "RJ12 doorlus", 122.55, 46.736, 180, J)
lolin(116.2304, 63.0428, 90)

# Power path (zone between H1, the module and C1).
place(D_LIB, "D_DO-41_SOD81_P10.16mm_Horizontal", "D1", "1N5817", 138.0, 38.4, 180, {"1": "A", "2": "P1_5V"})
place(R_LIB, R10, "R1", "3R3 0.6W", 138.0, 41.8, 180, {"1": "A", "2": "E"})
place(T_LIB, "TO-126-3_Vertical", "Q1", "BD140-16", 127.84, 46.0, 0, {"1": "E", "2": "B", "3": "BASE"})
place(T_LIB, "TO-92_Inline_Wide", "Q2", "BC557B", 137.2, 46.0, 0, {"1": "BASE", "2": "E", "3": "A"})
place(R_LIB, RV, "R2", "560R", 143.9, 44.4, 90, {"1": "BASE", "2": "GND"})
place(D_LIB, DV, "D2", "BAT85", 143.9, 49.0, 0, {"1": "A", "2": "B"})
place("Capacitor_THT", "CP_Radial_D18.0mm_P7.50mm", "C1", "10000uF 10V", 150.45, 39.95, 0, {"1": "B", "2": "GND"})

# Data line, supervisor, status LED (right of the module).
place(R_LIB, R7, "R3", "2k2", 136.5, 56.6, 0, {"1": "3V3", "2": "RX"})
place(D_LIB, "D_DO-35_SOD27_P7.62mm_Horizontal", "D3", "BAT85", 136.5, 60.4, 0, {"1": "DATA", "2": "RX"})
place(T_LIB, "TO-92_Inline_Wide", "U2", "MCP120-300", 136.8, 66.0, 0, {"1": "EN", "2": "3V3", "3": "GND"})
place("LED_THT", "LED_D5.0mm-4_RGB_Wide_Pins", "D4", "WP154A4SEJ3VBDZGC/CA", 149.0, 55.0, 0,
      {"1": "LRk", "2": "3V3", "3": "LBk", "4": "LGk"})
place(R_LIB, R7, "R4", "100R", 147.5, 60.0, 0, {"1": "LED_R", "2": "LRk"})
place(R_LIB, R7, "R5", "100R", 147.5, 63.0, 0, {"1": "LED_G", "2": "LGk"})
place(R_LIB, R7, "R6", "100R", 147.5, 66.0, 0, {"1": "LED_B", "2": "LBk"})

# ---------------------------------------------------------------- grid router
G = 0.1  # mm per cell
CLR = 0.25
NX, NY = int((X1 - X0) / G) + 1, int((Y1 - Y0) / G) + 1
LAYERS = (pcbnew.F_Cu, pcbnew.B_Cu)
net_id = {n: i for i, n in enumerate(NET_NAMES)}
FREE, HARD = -1, -2
owner = np.full((2, NY, NX), FREE, dtype=np.int16)


def cell(x, y):
    return int(round((y - Y0) / G)), int(round((x - X0) / G))


def xy(i, j):
    return X0 + j * G, Y0 + i * G


yy, xx = np.mgrid[0:NY, 0:NX]
XX = X0 + xx * G
YY = Y0 + yy * G

# Board edge keepout.
edge = (XX < X0 + 0.45) | (XX > X1 - 0.45) | (YY < Y0 + 0.45) | (YY > Y1 - 0.45)
owner[:, edge] = HARD

pad_cells = {}  # (ref, pad) -> (net, mask)
for fp in board.GetFootprints():
    for p in fp.Pads():
        pos = p.GetPosition()
        px, py = pos.x / 1e6, pos.y / 1e6
        sx, sy = p.GetSize().x / 1e6, p.GetSize().y / 1e6
        ang = fp.GetOrientationDegrees() % 180
        if abs(ang - 90) < 1:
            sx, sy = sy, sx
        if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
            r = p.GetDrillSize().x / 2e6
            mask = (XX - px) ** 2 + (YY - py) ** 2 <= (r + 0.05) ** 2
            owner[:, mask] = HARD
            continue
        if p.GetShape() == pcbnew.PAD_SHAPE_CIRCLE:
            mask = (XX - px) ** 2 + (YY - py) ** 2 <= (sx / 2) ** 2
        else:
            mask = (np.abs(XX - px) <= sx / 2) & (np.abs(YY - py) <= sy / 2)
        net = p.GetNetname()
        nid = net_id.get(net, HARD) if net else HARD
        owner[:, mask] = nid
        pad_cells[(fp.GetReference(), p.GetNumber())] = (net, mask)

DIRS = [(0, 1, 1.0), (1, 0, 1.0), (0, -1, 1.0), (-1, 0, 1.0),
        (1, 1, 1.414), (1, -1, 1.414), (-1, 1, 1.414), (-1, -1, 1.414)]
VIA_D = 0.7
VIA_COST = 12.0


def disc(r):
    k = int(math.ceil(r / G))
    a = np.arange(-k, k + 1)
    return (a[:, None] ** 2 + a[None, :] ** 2) * G * G <= r * r


def blocked_for(nid, half_w, extra=0.0):
    out = np.zeros_like(owner, dtype=bool)
    for L in range(2):
        other = (owner[L] != FREE) & (owner[L] != nid)
        out[L] = ndimage.binary_dilation(other, structure=disc(half_w + CLR + extra + 0.05))
    return out


def mark(path, nid, half_w):
    for L in range(2):
        m = np.zeros((NY, NX), dtype=bool)
        for (l, i, j) in path:
            if l == L:
                m[i, j] = True
        if m.any():
            m = ndimage.binary_dilation(m, structure=disc(half_w))
            owner[L][m & (owner[L] == FREE)] = nid
    for k in range(1, len(path)):
        if path[k][0] != path[k - 1][0]:
            i, j = path[k][1], path[k][2]
            d = disc(VIA_D / 2)
            r = d.shape[0] // 2
            for L in range(2):
                sub = owner[L, i - r:i + r + 1, j - r:j + r + 1]
                sub[d & (sub == FREE)] = nid


def route(net, a_mask, b_mask, prefer=None):
    """A* from cells in a_mask (both layers) to any cell in b_mask."""
    nid = net_id[net]
    half_w = POWER.get(net, SIGNAL_W) / 2
    blk = blocked_for(nid, half_w)
    vblk = blocked_for(nid, VIA_D / 2)
    goal = b_mask
    gi = np.argwhere(goal.any(axis=0))
    gc = gi.mean(axis=0)
    dist = {}
    prev = {}
    pq = []
    for L in range(2):
        for i, j in np.argwhere(a_mask[L]):
            if not blk[L, i, j] or owner[L, i, j] == nid:
                s = (L, int(i), int(j))
                dist[s] = 0.0
                heapq.heappush(pq, (0.0, s))
    while pq:
        d, s = heapq.heappop(pq)
        if d > dist.get(s, 1e18) + 1e-9:
            continue
        L, i, j = s
        if goal[L, i, j]:
            path = [s]
            while path[-1] in prev:
                path.append(prev[path[-1]])
            return path[::-1]
        layer_pen = 1.0 if prefer is None or prefer == L else 1.6
        for di, dj, c in DIRS:
            ni, nj = i + di, j + dj
            if not (0 <= ni < NY and 0 <= nj < NX):
                continue
            if blk[L, ni, nj] and not goal[L, ni, nj] and owner[L, ni, nj] != nid:
                continue
            ns = (L, ni, nj)
            nd = d + c * layer_pen
            if nd < dist.get(ns, 1e18):
                dist[ns] = nd
                prev[ns] = s
                h = math.hypot(ni - gc[0], nj - gc[1]) * 0.9
                heapq.heappush(pq, (nd + h, ns))
        ol = 1 - L
        if not vblk[0, i, j] and not vblk[1, i, j]:
            ns = (ol, i, j)
            nd = d + VIA_COST
            if nd < dist.get(ns, 1e18):
                dist[ns] = nd
                prev[ns] = s
                heapq.heappush(pq, (nd, ns))
    return None


def emit(path, net):
    w = POWER.get(net, SIGNAL_W)
    seg_start = path[0]
    last_dir = None
    pts = [path[0]]
    for k in range(1, len(path)):
        a, b = path[k - 1], path[k]
        if a[0] != b[0]:
            pts.append(a)
            pts.append(("via",) + a[1:])
            pts.append(b)
            last_dir = None
            continue
        dirn = (b[1] - a[1], b[2] - a[2])
        if last_dir is not None and dirn != last_dir:
            pts.append(a)
        last_dir = dirn
    pts.append(path[-1])
    cur = None
    for p in pts:
        if p[0] == "via":
            v = pcbnew.PCB_VIA(board)
            v.SetPosition(V(*xy(p[1], p[2])))
            v.SetWidth(MM(VIA_D))
            v.SetDrill(MM(0.35))
            v.SetNet(NETS[net])
            board.Add(v)
            cur = None
            continue
        if cur is not None and cur[0] == p[0] and (cur[1], cur[2]) != (p[1], p[2]):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(V(*xy(cur[1], cur[2])))
            t.SetEnd(V(*xy(p[1], p[2])))
            t.SetWidth(MM(w))
            t.SetLayer(LAYERS[p[0]])
            t.SetNet(NETS[net])
            board.Add(t)
        cur = p


def route_net(net, pins, prefer=None):
    nid = net_id[net]
    masks = [pad_cells[p][1] for p in pins]
    tree = np.zeros((2, NY, NX), dtype=bool)
    tree[:, masks[0]] = True
    remaining = list(range(1, len(masks)))
    while remaining:
        best = None
        for k in remaining:
            goal = np.zeros_like(tree)
            goal[:, masks[k]] = True
            path = route(net, tree, goal, prefer)
            if path is None:
                continue
            cost = len(path)
            if best is None or cost < best[0]:
                best = (cost, k, path)
            break  # nearest-first is good enough with the given pin order
        if best is None:
            print(f"!! could not route {net} to {pins[remaining[0]]}")
            return False
        _, k, path = best
        emit(path, net)
        mark(path, nid, POWER.get(net, SIGNAL_W) / 2)
        for (L, i, j) in path:
            tree[L, i, j] = True
        tree[:, masks[k]] = True
        remaining.remove(k)
    return True


TOP, BOT = 0, 1
ORDER = [
    ("E", [("R1", "2"), ("Q1", "1"), ("Q2", "2")], TOP),
    ("BASE", [("Q1", "3"), ("Q2", "1"), ("R2", "1")], BOT),
    ("A", [("D1", "1"), ("R1", "1"), ("Q2", "3"), ("D2", "1"), ("J2", "2"), ("J1", "2")], BOT),
    ("P1_5V", [("D1", "2"), ("J2", "1"), ("J1", "1")], TOP),
    ("B", [("Q1", "2"), ("C1", "1"), ("D2", "2"), ("U1", "1")], TOP),
    ("EN", [("U1", "9"), ("U2", "1")], BOT),
    ("3V3", [("U1", "16"), ("U2", "2"), ("R3", "1"), ("D4", "2")], BOT),
    ("RX", [("U1", "6"), ("R3", "2"), ("D3", "2")], BOT),
    ("DATA", [("D3", "1"), ("J2", "5"), ("J1", "5")], BOT),
    ("LED_R", [("U1", "10"), ("R4", "1")], TOP),
    ("LED_G", [("U1", "12"), ("R5", "1")], TOP),
    ("LED_B", [("U1", "13"), ("R6", "1")], TOP),
    ("LRk", [("R4", "2"), ("D4", "1")], TOP),
    ("LGk", [("R5", "2"), ("D4", "4")], TOP),
    ("LBk", [("R6", "2"), ("D4", "3")], TOP),
]
ok = True
for net, pins, pref in ORDER:
    r = route_net(net, pins, pref)
    print(f"{net:6s} {'ok' if r else 'FAILED'}")
    ok &= r

# ---------------------------------------------------------------- GND pours on both layers
for layer in LAYERS:
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(NETS["GND"])
    z.SetLocalClearance(MM(0.3))
    z.SetMinThickness(MM(0.25))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetThermalReliefGap(MM(0.4))
    z.SetThermalReliefSpokeWidth(MM(0.5))
    ol = z.Outline()
    ol.NewOutline()
    for x, y in ((X0, Y0), (X1, Y0), (X1, Y1), (X0, Y1)):
        ol.Append(MM(x), MM(y))
    board.Add(z)

# ---------------------------------------------------------------- silkscreen texts
def text(s, x, y, size=1.0, layer=pcbnew.F_SilkS, bold=False):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(s)
    t.SetLayer(layer)
    t.SetTextSize(V(size, size))
    t.SetTextThickness(MM(size * (0.2 if bold else 0.15)))
    t.SetPosition(V(x, y))
    if layer == pcbnew.B_SilkS:
        t.SetMirrored(True)
    board.Add(t)


text("SmartMeter v3.0  ESP32-C3", 148.0, 71.4, 1.0, bold=True)
text("Avans Hogeschool · Smart Energy", 148.0, 73.2, 0.8)
text("METER", 104.0, 31.2, 1.0, bold=True)
text("DOORLUS", 119.5, 31.2, 1.0, bold=True)
text("J2 +5V: alleen met USB-adapter op ESP", 128.0, 49.6, 0.7, layer=pcbnew.B_SilkS)

filler = pcbnew.ZONE_FILLER(board)
filler.Fill(board.Zones())
pcbnew.SaveBoard(OUT, board)
print("saved", OUT, "routing ok" if ok else "ROUTING INCOMPLETE")
