"""Rev 3.2: tidy the maze router's +1V8_DAC detour next to C92 (a dangling stub and a B.Cu zigzag
left from the old route) into one straight B.Cu segment between its two vias.
python3 rev32_filt_fix.py BOARD"""
import sys
from rev30lib import Board, B
bd = Board(sys.argv[1])
b = bd.b
KILL = [((25.3, 37.65), (26.45, 37.65)), ((27.6, 36.8), (27.15, 37.25)), ((27.6, 36.8), (28.0, 36.2)),
        ((28.0, 36.2), (28.0, 36.5)), ((28.0, 36.5), (28.35, 36.8)), ((28.35, 36.8), (28.75, 36.8)),
        ((28.75, 36.8), (29.1, 36.65))]
kill = {tuple(sorted(k)) for k in KILL}
n = 0
for t in list(b.GetTracks()):
    if t.GetClass() != "PCB_VIA" and t.GetNetname() == "/+1V8_DAC":
        if tuple(sorted([bd.pt(t.GetStart()), bd.pt(t.GetEnd())])) in kill:
            b.Delete(t); n += 1
assert n == len(KILL), n
bd.T("+1V8_DAC", B, [(27.15, 37.25), (29.1, 36.65)], w=0.25)
bd.save()
print("replaced", n, "segments")
