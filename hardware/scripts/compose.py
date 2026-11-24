"""Composes per-layer PNG exports into a realistic top/bottom render of the PCB."""
import json
import sys

import numpy as np
from PIL import Image, ImageDraw

img_dir, side, out = sys.argv[1], sys.argv[2], sys.argv[3]
S = "F" if side == "top" else "B"


def load(name):
    a = np.asarray(Image.open(f"{img_dir}/L_{name}.png").convert("L")).astype(np.float32) / 255.0
    return a < 0.5  # True where something is drawn


edge = load("Edge.Cuts")
cu, mask, silk = load(f"{S}.Cu"), load(f"{S}.Mask"), load(f"{S}.SilkS")
h, w = edge.shape
ys, xs = np.where(edge)
x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
meta = json.load(open(f"{img_dir}/holes.json"))
bx0, by0, bx1, by1 = meta["bbox"]
sx = (x1 - x0) / (bx1 - bx0)
sy = (y1 - y0) / (by1 - by0)

# Board area = inside the outline rectangle.
board = np.zeros_like(edge)
board[y0:y1 + 1, x0:x1 + 1] = True
# The edge line itself also shows up in the other exports; remove it there.
cu &= ~edge
mask &= ~edge
silk &= ~edge

rgb = np.zeros((h, w, 3), dtype=np.float32)
rgb[:] = (1.0, 1.0, 1.0)
green_base = np.array([0.05, 0.36, 0.20])
green_cu = np.array([0.12, 0.50, 0.28])
tin = np.array([0.80, 0.80, 0.78])
white = np.array([0.97, 0.97, 0.95])
rgb[board] = green_base
rgb[board & cu] = green_cu
rgb[board & mask] = tin
rgb[board & silk & ~mask] = white

im = Image.fromarray((rgb * 255).astype(np.uint8))
d = ImageDraw.Draw(im)
for x, y, dia in meta["holes"]:
    px = x0 + (x - bx0) * sx
    py = y0 + (y - by0) * sy
    if side == "bottom":
        pass
    r = dia / 2 * sx
    d.ellipse((px - r, py - r, px + r, py + r), fill=(250, 250, 250))
im = im.crop((x0 - 10, y0 - 10, x1 + 11, y1 + 11))
if side == "bottom":
    im = im.transpose(Image.FLIP_LEFT_RIGHT)
im.save(out)
print(out, im.size)
