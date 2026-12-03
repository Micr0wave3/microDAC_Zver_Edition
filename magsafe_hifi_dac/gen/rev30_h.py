"""Rev 3.0, step H: the worst edge offenders move in from the board edge (the case's gasket lip
needs a clear band): the two 100 uF charger-bulk caps and C71 sat 0.4 mm from the edge.

- C72 moves to the free patch above H4 (over the VBUS_CHG In2 plane), C73 turns upright where
  C72 / C73 were, C71 turns upright; each pad gets a short stub to its own plane via
Input / output: the board on the project path."""
import pcbnew
from rev30lib import Board, F, B, clean_stitching
from pcblib import P

bd = Board()
b = bd.b
MOVE = {"C72": (59.2, 86.4, 0), "C73": (60.85, 73.1, 90), "C71": (61.2, 82.4, 90)}
bd.rip_from_pads(list(MOVE), verbose=True)
for ref, (x, y, r) in MOVE.items():
    f = bd.fp(ref)
    f.SetPosition(P(x, y)); f.SetOrientationDegrees(r)
clean_stitching(bd, refs=set(MOVE))
VIAS = {("C72", "1"): [(57.2, 85.1), (57.2, 87.7)], ("C72", "2"): [(61.2, 85.1), (61.2, 87.7)],
        ("C73", "1"): [(59.75, 74.58), (59.75, 75.35)], ("C73", "2"): [(61.95, 71.62), (61.95, 72.45)],
        ("C71", "1"): [(62.1, 83.5)], ("C71", "2"): [(62.1, 81.4)]}
for (ref, num), vias in VIAS.items():
    p = bd.padxy(ref, num)
    net = bd.pad(ref, num).GetNetname()
    for v in vias:
        bd.T(net, F, [p, v], 0.4)
        bd.V(net, v, 0.6, 0.3)
print("overlaps:", bd.overlaps(refs=set(MOVE)))
bd.save()
