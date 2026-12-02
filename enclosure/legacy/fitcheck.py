"""Checks the assembled SmartMeter v3 PCB against an enclosure STL (base + lid side by side).

The PCB sits rotated 180 deg in the base (RJ12 jacks at the open part of the y=0 wall, USB at the
x=68 end), resting in the wall grooves (bottom at z=6.0). Components are modelled as boxes/cylinders.
"""
import sys

import manifold3d as mf
import matplotlib
import numpy as np
import trimesh

matplotlib.use("Agg")
import matplotlib.pyplot as plt

STL, IMG, DZ = sys.argv[1], sys.argv[2], float(sys.argv[3])
PCB_Z0, PCB_T = 6.0, 1.6
TOP = PCB_Z0 + PCB_T


def to_box(px, py):
    return 2.0 + (163.83 - px), 2.1 + (py - 29.464)


def mfm(t):
    return mf.Manifold(mf.Mesh(vert_properties=np.asarray(t.vertices, dtype=np.float32), tri_verts=np.asarray(t.faces, dtype=np.uint32)))


mesh = trimesh.load(STL)
base, lid = mesh.split(only_watertight=False)
if base.bounds[0][1] < lid.bounds[0][1]:
    base, lid = lid, base
# Lid into base coordinates: flipped over x, inner face (lid z=2) at base z = 26 + DZ.
lv = lid.vertices.copy()
lid_inner = 26.0 + DZ
lv = np.c_[lv[:, 0] + 0.9, -29.85 - lv[:, 1], (lid_inner + 2.0) - lv[:, 2]]
lid_b = trimesh.Trimesh(lv, lid.faces[:, ::-1], process=True)

parts = []  # (name, manifold)


def box(name, px0, py0, px1, py1, h, z0=TOP):
    x0, y0 = to_box(px1, py0)
    x1, y1 = to_box(px0, py1)
    parts.append((name, mf.Manifold.cube((x1 - x0, y1 - y0, h)).translate((x0, y0, z0))))


def cylinder(name, px, py, r, h, z0=TOP):
    x, y = to_box(px, py)
    parts.append((name, mf.Manifold.cylinder(h, r, r, 64).translate((x, y, z0))))


box("PCB", 97.6, 29.5, 163.8, 76.7, PCB_T, PCB_Z0)
cylinder("C1 (Elite 18x40)", 154.2, 39.95, 9.0, 41.0)
box("U1 LOLIN op headers", 99.13, 50.24, 133.33, 75.84, 13.5)
box("J1 RJ12", 97.6, 31.5, 111.9, 48.4, 13.5)
box("J2 RJ12", 112.2, 31.5, 126.5, 48.4, 13.5)
box("Q1 BD140 staand", 126.2, 43.8, 134.6, 47.4, 15.0)
cylinder("D4 led (3 mm boven print)", 152.24, 55.0, 2.9, 11.6)
box("Q2/U2 TO-92", 136.2, 44.0, 142.4, 48.0, 8.0)

base_m, lid_m = mfm(base), mfm(lid_b)
print(f"inner lid face at z={lid_inner:.1f}, PCB top at z={TOP:.1f}, free height {lid_inner - TOP:.1f} mm")
ok = True
for name, p in parts:
    if name == "PCB":
        continue
    vb = (p ^ base_m).volume()
    vl = (p ^ lid_m).volume()
    top = p.bounding_box()[5]
    flag = "OK" if vb < 0.5 and vl < 0.5 else "BOTSING"
    ok &= flag == "OK"
    print(f"{name:28s} top z={top:5.1f}  ruimte tot deksel {lid_inner - top:5.1f} mm  overlap bodem {vb:6.1f} mm3  deksel {vl:6.1f} mm3  {flag}")

# LED vs window
lx, ly = to_box(152.24, 55.0)
hole_lid = np.array([11.29, -56.59])
hx, hy = hole_lid[0] + 0.9, -29.85 - hole_lid[1]
print(f"led centre ({lx:.2f},{ly:.2f}), window centre ({hx:.2f},{hy:.2f}), offset {np.hypot(lx - hx, ly - hy):.2f} mm")
print("ALLES PAST" if ok else "ER ZIJN BOTSINGEN")

# Section render through the C1 centre and the LED.
fig, axes = plt.subplots(1, 2, figsize=(14, 6))
for ax, (axis, val, title) in zip(axes, ((1, to_box(154.2, 39.95)[1], "doorsnede door C1 (y)"), (0, to_box(152.24, 55.0)[0], "doorsnede door led en lichtkoker (x)"))):
    plane_o = [0, 0, 0]
    plane_o[axis] = val
    normal = [0, 0, 0]
    normal[axis] = 1
    for t, colour in ((base, "#293d66"), (lid_b, "#047563")):
        sec = t.section(plane_origin=plane_o, plane_normal=normal)
        if sec is None:
            continue
        for e in sec.discrete:
            ax.plot(e[:, 0 if axis == 1 else 1], e[:, 2], color=colour, lw=1.2)
    for name, p in parts:
        mesh_p = p.to_mesh()
        tp = trimesh.Trimesh(mesh_p.vert_properties[:, :3], mesh_p.tri_verts)
        sec = tp.section(plane_origin=plane_o, plane_normal=normal)
        if sec is None:
            continue
        for e in sec.discrete:
            ax.fill(e[:, 0 if axis == 1 else 1], e[:, 2], alpha=0.35, color="#c0392b" if "C1" in name else "#a15f00")
    ax.set_aspect("equal")
    ax.grid(alpha=0.3)
    ax.set_title(title)
    ax.set_xlabel("x (mm)" if axis == 1 else "y (mm)")
    ax.set_ylabel("z (mm)")
fig.tight_layout()
fig.savefig(IMG, dpi=110)
