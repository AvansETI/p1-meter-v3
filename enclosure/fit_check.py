"""Fit check: shell vs. part envelopes from board.json, base vs. lid. Exit 1 on interference."""
import sys
from build123d import *
import enclosure as e

b, l = e.build()
bad = 0
for ref, k in e.keepouts():
    for name, s in (("base", b), ("lid", l)):
        v = (s & k).volume
        if v > 0.5:
            print(f"INTERFERENCE {ref} x {name}: {v:.1f} mm3"); bad += 1
u1 = next(q for q in e.B["parts"] if q["ref"] == "U1")
plen = 10 + (u1["x0"] - e.x_min)      # plug overmould from outside the wall up to the connector face
plug = Pos(e.x_min - 10 + plen / 2, 13.67, e.USB_Z) * (Rot(0, 90, 0) * extrude(SlotOverall(13.0, 5.0, rotation=90), plen / 2, both=True))
if (b & plug).volume > 0.5 or (l & plug).volume > 0.5:
    print("USB plug does not fit the window"); bad += 1
if (b & l).volume > 0.5: print("base and lid overlap", (b & l).volume); bad += 1
print("OK" if not bad else f"{bad} problem(s)"); sys.exit(1 if bad else 0)
