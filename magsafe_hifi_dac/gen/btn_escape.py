"""Rev 2.3, step 4: hand-routed escape of the five button lines out of the pocket north of the XMOS.

Pin 52 (VDDIOT) now goes straight up to its decoupling cap C33 instead of across the pocket.
The five lanes leave the pins north, step east past C28 and its +0V9 via, turn east as nested L's
(0.5 mm pitch on the horizontal run so the vias can peel off) and end where each drops to B.Cu.
The long run to the pull-ups is done by maze.py from those points."""
import pcbnew
from pcblib import OX, OY, P, mm
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM
def pt(v): return (round(L(v.x) - OX, 2), round(L(v.y) - OY, 2))

# old pin-52 hook and the dangling end of the cut trunk
OLD = [((31.6, 68.38), (30.9, 69.09)), ((30.3, 67.08), (31.6, 68.38)), ((31.82, 68.17), (31.6, 68.38))]
seen, gone = set(), []
for t in list(b.GetTracks()):
    if t.GetNetname() != "/+1V8_D" or t.GetClass() == "PCB_VIA":
        continue
    a, c = pt(t.GetStart()), pt(t.GetEnd())
    if ((a, c) in OLD or (c, a) in OLD) and t.m_Uuid.AsString() not in seen:
        seen.add(t.m_Uuid.AsString()); gone.append(t)
assert len(gone) == 3, len(gone)
for t in gone:
    b.Delete(t)
# the short (30.9,69.09)-(30.9,69.5) pad stub stays; continue it up to C33.1
def poly(net, pts, w):
    ni = b.FindNet(net); assert ni is not None, net
    for u, v in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(b); t.SetStart(P(*u)); t.SetEnd(P(*v)); t.SetLayer(pcbnew.F_Cu)
        t.SetWidth(mm(w)); t.SetNet(ni); t.SetLocked(True); b.Add(t)
poly("/+1V8_D", [(30.9, 69.09), (30.9, 67.68), (30.3, 67.08)], 0.2)

from design2 import BY_REF
PIN = {"46": 0, "47": 1, "48": 2, "50": 3, "51": 4}
NET = {k: "/" + BY_REF["U9"]["nets"][k] for k in PIN}
LANES = {
    NET["46"]:  [(33.3, 69.5), (33.3, 69.2), (33.75, 68.75), (33.75, 64.9), (34.05, 64.6), (40.6, 64.6)],
    NET["47"]:  [(32.9, 69.5), (32.9, 69.1), (33.45, 68.55), (33.45, 64.4), (33.75, 64.1), (39.9, 64.1)],
    NET["48"]:  [(32.5, 69.5), (32.5, 69.0), (33.15, 68.35), (33.15, 63.9), (33.45, 63.6), (39.2, 63.6)],
    NET["50"]: [(31.7, 69.5), (31.7, 68.95), (31.55, 68.8), (31.55, 63.4), (31.85, 63.1), (38.5, 63.1)],
    NET["51"]: [(31.3, 69.5), (31.3, 68.95), (31.25, 68.9), (31.25, 62.9), (31.55, 62.6), (37.8, 62.6)],
}
for net, pts in LANES.items():
    poly(net, pts, 0.15)
pcbnew.SaveBoard(PCB, b)
print("escape lanes added; ends:", {n: p[-1] for n, p in LANES.items()})
