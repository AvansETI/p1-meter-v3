#!/usr/bin/env python3
"""Export board geometry from the KiCad PCB to enclosure/board.json (needs KiCad's pcbnew module).

Coordinates are converted to a local frame: x to the right from the left board edge, y UP from the bottom
board edge (KiCad y points down), so the RJ12 edge ends up at the top (y = board height).
"""
import json, sys
import pcbnew

PCB = sys.argv[1] if len(sys.argv) > 1 else "../hardware/pcb/smartmeter-v3.1.kicad_pcb"
OUT = sys.argv[2] if len(sys.argv) > 2 else "board.json"
# Height above the board top (mm) per footprint; assumptions, see enclosure/README.md
HEIGHT = {"J1": 12.0, "J2": 12.0, "C1": 20.0, "U3": 16.0, "Q1": 11.0, "Q2": 5.5, "U2": 5.5, "C2": 5.0,
          "U1": 16.0}
board = pcbnew.LoadBoard(PCB)
bb = board.GetBoardEdgesBoundingBox()
x0, y1 = pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetBottom())
mm = pcbnew.ToMM
data = {"width": round(mm(bb.GetWidth()), 2), "height": round(mm(bb.GetHeight()), 2), "thickness": 1.6,
        "holes": [], "parts": [], "pads": []}
for f in board.GetFootprints():
    r = f.GetReference()
    if r.startswith("H"):
        data["holes"].append([round(mm(f.GetX()) - x0, 2), round(y1 - mm(f.GetY()), 2)])
        continue
    b = f.GetBoundingBox(False, False)
    data["parts"].append({"ref": r, "x0": round(mm(b.GetLeft()) - x0, 2), "x1": round(mm(b.GetRight()) - x0, 2),
                          "y0": round(y1 - mm(b.GetBottom()), 2), "y1": round(y1 - mm(b.GetTop()), 2),
                          "h": HEIGHT.get(r, 3.5)})
    for p in f.Pads():
        data["pads"].append([round(mm(p.GetX()) - x0, 2), round(y1 - mm(p.GetY()), 2)])
# MNEXT logo: filled polygons on the front silkscreen, local frame
data["logo"] = []
for d in board.GetDrawings():
    if d.GetLayerName() == "F.Silkscreen" and d.GetClass() == "PCB_SHAPE" and d.GetShapeStr() == "Polygon":
        poly = d.GetPolyShape()
        for i in range(poly.OutlineCount()):
            o = poly.Outline(i)
            data["logo"].append([[round(mm(o.CPoint(k).x) - x0, 3), round(y1 - mm(o.CPoint(k).y), 3)]
                                 for k in range(o.PointCount())])
json.dump(data, open(OUT, "w"), indent=1)
print(OUT, data["width"], data["height"], len(data["parts"]), "parts")
