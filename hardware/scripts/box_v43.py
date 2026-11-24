"""Adapts enclosure v4.2 (STL) to the SmartMeter v3 board: taller walls for C1, LED hole moved, light tube.

Part A (base) and part B (lid) are printed side by side, as in v4.2. Coordinates are those of the v4.2 STL.
"""
import sys

import manifold3d as mf
import numpy as np
import trimesh

SRC, OUT = sys.argv[1], sys.argv[2]
DZ = 25.0  # extra inner height: Elite ED1A103MNN1840 is 40 mm tall
# LED moved on the PCB by (+7.71, +1.09) mm (v3 vs rev 2.1, PCB coordinates). The PCB sits rotated
# 180 deg in the box, so in base coordinates the LED moves (-7.71, +1.09); the lid is flipped over
# its x axis (base y = -31 - lid y), so in lid coordinates it moves (-7.71, -1.09).
OLD_HOLE = np.array([19.0, -55.5])
NEW_HOLE = OLD_HOLE + np.array([-7.71, -1.09])
HOLE_R = 4.75 / 2
LID_SURFACE = 2.0  # inner face of the lid plate (lid coordinates)
LID_INNER_BOX_Z = 26.0 + DZ  # inner face of the lid in base coordinates after the change
TUBE_BOTTOM_BOX_Z = 22.0  # LED tip is at about 19 mm when soldered 3 mm above the PCB
TUBE_LEN = LID_INNER_BOX_Z - TUBE_BOTTOM_BOX_Z
TUBE_R_OUT, TUBE_R_IN = 3.8, 2.8

mesh = trimesh.load(SRC)
base, lid = mesh.split(only_watertight=False)
if base.bounds[0][1] < lid.bounds[0][1]:
    base, lid = lid, base

# Stretch: everything above the cut moves up; only vertical wall faces cross the cuts.
vb = base.vertices.copy()
vb[vb[:, 2] > 20.0, 2] += DZ
base = trimesh.Trimesh(vb, base.faces, process=True)
vl = lid.vertices.copy()
vl[vl[:, 2] > 3.0, 2] += DZ
lid = trimesh.Trimesh(vl, lid.faces, process=True)


def to_manifold(t):
    return mf.Manifold(mf.Mesh(vert_properties=np.asarray(t.vertices, dtype=np.float32),
                               tri_verts=np.asarray(t.faces, dtype=np.uint32)))


def cyl(r, z0, z1, xy, n=96):
    return mf.Manifold.cylinder(z1 - z0, r, r, n).translate((float(xy[0]), float(xy[1]), z0))


lid_m = to_manifold(lid)
lid_m = lid_m + cyl(HOLE_R + 0.35, -2.0, LID_SURFACE, OLD_HOLE)  # close the old hole
tube = cyl(TUBE_R_OUT, LID_SURFACE - 0.01, LID_SURFACE + TUBE_LEN, NEW_HOLE) - cyl(TUBE_R_IN, LID_SURFACE - 1, LID_SURFACE + TUBE_LEN + 1, NEW_HOLE)
lid_m = lid_m + tube
lid_m = lid_m - cyl(HOLE_R, -3.0, LID_SURFACE + 0.5, NEW_HOLE)  # new window
out = lid_m.to_mesh()
lid = trimesh.Trimesh(out.vert_properties[:, :3], out.tri_verts, process=True)

both = trimesh.util.concatenate([base, lid])
both.export(OUT)
base.export(OUT.replace(".stl", "-bodem.stl"))
lid.export(OUT.replace(".stl", "-deksel.stl"))
for name, t in (("bodem", base), ("deksel", lid), ("beide", both)):
    print(name, "watertight", t.is_watertight, "bounds", t.bounds.round(2).tolist(), "volume", round(t.volume, 1))
print("new hole (lid coords)", NEW_HOLE.round(2).tolist(), "tube length", TUBE_LEN)
