"""Builds the SmartMeter v3.1 PCB from the v3 reference board.

v3.1 change (see ../notes/v3.1/README.md): the ESP is fed through the 3V3 pin of the LOLIN from an own
through-hole LDO (U3, MCP1825S-3302E/AB, TO-220) so C1 is no longer on VBUS.
  - U1 pin 1 (5V/VBUS pin) and D2 anode move to the new net VBUS (no longer net B).
  - net B (Q1 collector, C1+) now also feeds U3 VIN; U3 VOUT drives net 3V3 (U1 pin 16, U2, R3, D4).
  - C2 (1 uF) on the output of U3.
Placement of all v3 parts is kept (outline, holes, RJ12, module, C1); only the routing is redone with the
simple grid router also used by build.py.

Usage (KiCad 7 python): python3 build_v3_1.py <in v3.kicad_pcb> <out v3.1 .kicad_pcb>
"""

import heapq
import math
import os
import sys

import numpy as np
import pcbnew
from scipy import ndimage

SRC, OUT = sys.argv[1], sys.argv[2]
FPLIB = os.environ.get("KICAD7_FOOTPRINT_DIR", "/usr/share/kicad/footprints")
MM = pcbnew.FromMM
U3_POS = (
    float(os.environ.get("U3X", 137.0)),
    float(os.environ.get("U3Y", 73.5)),
    float(os.environ.get("U3R", 0)),
)
C2_POS = (
    float(os.environ.get("C2X", 146.8)),
    float(os.environ.get("C2Y", 72.4)),
    float(os.environ.get("C2R", 90)),
)


def V(x, y):
    return pcbnew.VECTOR2I(MM(x), MM(y))


def strip_tracks(src, dst):
    """Copy a .kicad_pcb without its (segment ...) and (via ...) items (pcbnew's python Remove breaks the wrapper)."""
    text = open(src).read()
    out, i, n = [], 0, len(text)
    while i < n:
        m = min((k for k in (text.find("\n  (segment", i), text.find("\n  (via", i)) if k >= 0), default=-1)
        if m < 0:
            out.append(text[i:])
            break
        out.append(text[i:m])
        depth, j = 0, m + 1
        while True:
            c = text[j]
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    break
            j += 1
        i = j + 1
    open(dst, "w").write("".join(out))


TMP = OUT + ".strip.kicad_pcb"
strip_tracks(SRC, TMP)
board = pcbnew.LoadBoard(TMP)
os.remove(TMP)
ds = board.GetDesignSettings()
ds.m_TrackMinWidth = MM(0.25)
ds.m_MinClearance = MM(0.2)
ds.m_ViasMinSize = MM(0.6)
ds.m_MinThroughDrill = MM(0.3)
ds.SetCustomTrackWidth(MM(0.3))

NETS = dict(board.GetNetsByName().items())
NETS = {str(k): v for k, v in NETS.items() if str(k)}
# ---------------------------------------------------------------- strip v3 routing

# ---------------------------------------------------------------- nets
vbus = pcbnew.NETINFO_ITEM(board, "VBUS")
board.Add(vbus)
NETS["VBUS"] = vbus

fps = {f.GetReference(): f for f in board.GetFootprints()}


def setnet(ref, pad, net):
    for p in fps[ref].Pads():
        if p.GetNumber() == pad:
            p.SetNet(NETS[net])
            return
    raise SystemExit(f"{ref}.{pad} not found")


setnet("U1", "1", "VBUS")
setnet("D2", "2", "VBUS")


# ---------------------------------------------------------------- new parts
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
    fps[ref] = fp
    return fp


# MCP1825S TO-220: 1 = VIN, 2 = GND (tab), 3 = VOUT (datasheet DS22056B table 3-1).
place(
    "Package_TO_SOT_THT",
    "TO-220-3_Vertical",
    "U3",
    "MCP1825S-3302E/AB",
    *U3_POS,
    {"1": "B", "2": "GND", "3": "3V3"},
)
place(
    "Capacitor_THT",
    "C_Rect_L4.0mm_W2.5mm_P2.50mm",
    "C2",
    "1uF 10V",
    *C2_POS,
    {"1": "3V3", "2": "GND"},
)

for ref in ("U3", "C2"):
    for p in fps[ref].Pads():
        if p.GetNetname() == "GND":
            p.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

# ---------------------------------------------------------------- silkscreen
# Re-use the two v3 title texts (removing items breaks the python wrapper) and move the MNEXT logo 1.5 mm
# to the right to make room for C2.
for d in board.GetDrawings():
    cls = d.GetClass()
    if cls == "PCB_TEXT":
        t = d.GetText()
        if t == "SmartMeter v3.0":
            d.SetText("SmartMeter v3.1  ESP32-C3")
            d.SetPosition(V(113.0, 32.0))
        elif t == "ESP32-C3":
            d.SetText("SmartMeter v3.1  ESP32-C3")
            d.SetLayer(pcbnew.B_SilkS)
            d.SetMirrored(True)
            d.SetPosition(V(113.0, 32.0))
        elif t.startswith("Avans"):
            d.SetPosition(V(113.0, 34.3))
    elif cls == "PCB_SHAPE" and d.GetLayer() == pcbnew.F_SilkS:
        pos = d.GetPosition()
        if pos.x > MM(145) and pos.y > MM(68):
            d.Move(V(1.5, 0))

# ---------------------------------------------------------------- grid router (as in build.py)
X0, Y0, X1, Y1 = 97.536, 29.464, 163.83, 76.708
G, CLR = 0.1, 0.25
NX, NY = int((X1 - X0) / G) + 1, int((Y1 - Y0) / G) + 1
LAYERS = (pcbnew.F_Cu, pcbnew.B_Cu)
NET_NAMES = [
    "GND",
    "P1_5V",
    "A",
    "E",
    "BASE",
    "B",
    "DATA",
    "RX",
    "3V3",
    "EN",
    "LED_R",
    "LED_G",
    "LED_B",
    "LRk",
    "LGk",
    "LBk",
    "VBUS",
]
POWER = {
    "P1_5V": 0.6,
    "A": 0.6,
    "E": 0.6,
    "B": 0.8,
    "GND": 0.6,
    "3V3": 0.6,
    "VBUS": 0.5,
}
SIGNAL_W = 0.3
net_id = {n: i for i, n in enumerate(NET_NAMES)}
FREE, HARD = -1, -2
owner = np.full((2, NY, NX), FREE, dtype=np.int16)
yy, xx = np.mgrid[0:NY, 0:NX]
XX = X0 + xx * G
YY = Y0 + yy * G
edge = (XX < X0 + 0.45) | (XX > X1 - 0.45) | (YY < Y0 + 0.45) | (YY > Y1 - 0.45)
owner[:, edge] = HARD

pad_cells = {}
pad_center = {}
for fp in board.GetFootprints():
    for p in fp.Pads():
        pos = p.GetPosition()
        px, py = pos.x / 1e6, pos.y / 1e6
        sx, sy = p.GetSize().x / 1e6, p.GetSize().y / 1e6
        ang = p.GetOrientationDegrees() % 180  # absolute in KiCad 7
        if abs(ang - 90) < 1:
            sx, sy = sy, sx
        if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
            r = p.GetDrillSize().x / 2e6
            owner[:, (XX - px) ** 2 + (YY - py) ** 2 <= (r + 0.05) ** 2] = HARD
            continue
        if p.GetShape() == pcbnew.PAD_SHAPE_CIRCLE:
            mask = (XX - px) ** 2 + (YY - py) ** 2 <= (sx / 2) ** 2
        else:
            mask = (np.abs(XX - px) <= sx / 2) & (np.abs(YY - py) <= sy / 2)
        net = p.GetNetname()
        nid = net_id.get(net, HARD) if net else HARD
        owner[:, mask] = nid
        pad_cells[(fp.GetReference(), p.GetNumber())] = (net, mask)
        pad_center[(fp.GetReference(), p.GetNumber())] = (px, py)

DIRS = [
    (0, 1, 1.0),
    (1, 0, 1.0),
    (0, -1, 1.0),
    (-1, 0, 1.0),
    (1, 1, 1.414),
    (1, -1, 1.414),
    (-1, 1, 1.414),
    (-1, -1, 1.414),
]
VIA_D, VIA_COST = 0.7, 12.0


def disc(r):
    k = int(math.ceil(r / G))
    a = np.arange(-k, k + 1)
    return (a[:, None] ** 2 + a[None, :] ** 2) * G * G <= r * r


def blocked_for(nid, half_w, extra=0.0):
    out = np.zeros_like(owner, dtype=bool)
    for L in range(2):
        other = (owner[L] != FREE) & (owner[L] != nid)
        out[L] = ndimage.binary_dilation(
            other, structure=disc(half_w + CLR + extra + 0.05)
        )
    return out


def mark(path, nid, half_w):
    for L in range(2):
        m = np.zeros((NY, NX), dtype=bool)
        for l, i, j in path:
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
                sub = owner[L, i - r : i + r + 1, j - r : j + r + 1]
                sub[d & (sub == FREE)] = nid


def route(net, a_mask, b_mask, prefer=None):
    nid = net_id[net]
    half_w = POWER.get(net, SIGNAL_W) / 2
    blk = blocked_for(nid, half_w)
    vblk = blocked_for(nid, VIA_D / 2)
    goal = b_mask
    gc = np.argwhere(goal.any(axis=0)).mean(axis=0)
    dist, prev, pq = {}, {}, []
    for L in range(2):
        for i, j in np.argwhere(a_mask[L]):
            if not blk[L, i, j] or owner[L, i, j] == nid:
                s = (L, int(i), int(j))
                dist[s] = 0.0
                heapq.heappush(pq, (0.0, 0.0, s))
    while pq:
        _, d, s = heapq.heappop(pq)
        if d > dist.get(s, 1e18) + 1e-9:
            continue
        L, i, j = s
        if goal[L, i, j]:
            path = [s]
            while path[-1] in prev:
                path.append(prev[path[-1]])
            return path[::-1]
        pen = 1.0 if prefer is None or prefer == L else 1.6
        for di, dj, c in DIRS:
            ni, nj = i + di, j + dj
            if not (0 <= ni < NY and 0 <= nj < NX):
                continue
            if blk[L, ni, nj] and not goal[L, ni, nj] and owner[L, ni, nj] != nid:
                continue
            ns = (L, ni, nj)
            nd = d + c * pen
            if nd < dist.get(ns, 1e18):
                dist[ns] = nd
                prev[ns] = s
                heapq.heappush(pq, (nd + math.hypot(ni - gc[0], nj - gc[1]) * 0.9, nd, ns))
        if not vblk[0, i, j] and not vblk[1, i, j]:
            ns = (1 - L, i, j)
            nd = d + VIA_COST
            if nd < dist.get(ns, 1e18):
                dist[ns] = nd
                prev[ns] = s
                heapq.heappush(pq, (nd, nd, ns))
    return None


def xy(i, j):
    return X0 + j * G, Y0 + i * G


def stub(net, a, b, w, layer):
    if abs(a[0] - b[0]) < 1e-6 and abs(a[1] - b[1]) < 1e-6:
        return
    t = pcbnew.PCB_TRACK(board)
    t.SetStart(V(*a))
    t.SetEnd(V(*b))
    t.SetWidth(MM(w))
    t.SetLayer(layer)
    t.SetNet(NETS[net])
    board.Add(t)


def emit(path, net):
    w = POWER.get(net, SIGNAL_W)
    for end in (path[0], path[-1]):  # end on a pad: continue to its centre so KiCad sees the connection
        for (ref, pad), (n, m) in pad_cells.items():
            if n == net and m[end[1], end[2]]:
                stub(net, xy(end[1], end[2]), pad_center[(ref, pad)], w, LAYERS[end[0]])
                break
    pts, last_dir = [path[0]], None
    for k in range(1, len(path)):
        a, b = path[k - 1], path[k]
        if a[0] != b[0]:
            pts += [a, ("via",) + a[1:], b]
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
        k = remaining[0]
        goal = np.zeros_like(tree)
        goal[:, masks[k]] = True
        path = route(net, tree, goal, prefer)
        if path is None:
            print(f"!! could not route {net} to {pins[k]}")
            return False
        emit(path, net)
        mark(path, nid, POWER.get(net, SIGNAL_W) / 2)
        for L, i, j in path:
            tree[L, i, j] = True
        tree[:, masks[k]] = True
        remaining.remove(k)
    return True


TOP, BOT = 0, 1
ORDER = [
    ("E", [("R1", "2"), ("Q1", "1"), ("Q2", "2")], TOP),
    ("BASE", [("Q1", "3"), ("Q2", "1"), ("R2", "1")], BOT),
    (
        "A",
        [("D1", "1"), ("R1", "1"), ("Q2", "3"), ("D2", "1"), ("J2", "2"), ("J1", "2")],
        BOT,
    ),
    ("P1_5V", [("D1", "2"), ("J2", "1"), ("J1", "1")], TOP),
    ("B", [("Q1", "2"), ("C1", "1"), ("U3", "1")], TOP),
    ("VBUS", [("U1", "1"), ("D2", "2")], BOT),
    (
        "3V3",
        [("U3", "3"), ("C2", "1"), ("U1", "16"), ("U2", "2"), ("R3", "1"), ("D4", "2")],
        BOT,
    ),
    ("EN", [("U1", "9"), ("U2", "1")], BOT),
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

# The two GND pours of the v3 board are kept and refilled.
pcbnew.ZONE_FILLER(board).Fill(board.Zones())
pcbnew.SaveBoard(OUT, board)
print("saved", OUT, "routing ok" if ok else "ROUTING INCOMPLETE")
