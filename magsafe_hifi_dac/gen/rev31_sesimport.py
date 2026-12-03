"""FR_PCB=board python3 rev31_sesimport.py <ses> [nets|ALL]: add the Freerouting copper of the listed
nets (ALL: every net but GND) to the board, skipping wires that duplicate existing copper."""
import sys
import pcbnew
import os
PCB = os.environ.get("FR_PCB", "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb")
ses = sys.argv[1]
# import only the new copper of the nets that were open, ignoring anything that duplicates existing
# copper (Freerouting writes the locked wires back too, rounded to its resolution)
import sexp
from sexp import find, find1
from pcblib import mm
b2 = pcbnew.LoadBoard(PCB)
NETS = set(sys.argv[2].split(",")) if len(sys.argv) > 2 else {"/I2C_SDA", "/I2C_SCL"}
if NETS == {"ALL"}:
    NETS = {n for n in b2.GetNetsByName().keys() if n and str(n) != "GND"}
    NETS = {str(n) for n in NETS}
S = sexp.parse(open(ses).read())
routes = find1(S, "routes"); res = find1(routes, "resolution")
scale = {"um": 1e-3, "mm": 1.0, "mil": 0.0254, "inch": 25.4}[str(res[1])] / float(res[2])
L = pcbnew.ToMM
old = []
for t in b2.GetTracks():
    if t.GetNetname() in NETS:
        if t.GetClass() == "PCB_VIA":
            old.append(("v", L(t.GetPosition().x), L(t.GetPosition().y)))
        else:
            old.append(("t", L(t.GetStart().x), L(t.GetStart().y), L(t.GetEnd().x), L(t.GetEnd().y), t.GetLayer()))
def dup_seg(x1, y1, x2, y2, lay):
    for o in old:
        if o[0] == "t" and o[5] == lay and ((abs(o[1]-x1) < .005 and abs(o[2]-y1) < .005 and abs(o[3]-x2) < .005 and abs(o[4]-y2) < .005)
                                            or (abs(o[1]-x2) < .005 and abs(o[2]-y2) < .005 and abs(o[3]-x1) < .005 and abs(o[4]-y1) < .005)):
            return True
    return False
nt = nv = 0
lay_of = {"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu}
for n in find(find1(routes, "network_out"), "net"):
    name = str(n[1])
    if name not in NETS:
        continue
    net = b2.FindNet(name)
    for w in find(n, "wire"):
        pth = find1(w, "path")
        lay, width = lay_of[str(pth[1])], float(pth[2]) * scale
        c = [float(v) * scale for v in pth[3:]]
        pts = [(c[i], -c[i + 1]) for i in range(0, len(c) - 1, 2)]
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            if dup_seg(x1, y1, x2, y2, lay) or (abs(x1 - x2) < 1e-6 and abs(y1 - y2) < 1e-6):
                continue
            t = pcbnew.PCB_TRACK(b2)
            t.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1))); t.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
            t.SetLayer(lay); t.SetWidth(mm(width)); t.SetNet(net); b2.Add(t); nt += 1
    for v in find(n, "via"):
        x, y = float(v[2]) * scale, -float(v[3]) * scale
        if any(o[0] == "v" and abs(o[1] - x) < .005 and abs(o[2] - y) < .005 for o in old):
            continue
        vv = pcbnew.PCB_VIA(b2)
        vv.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y))); vv.SetViaType(pcbnew.VIATYPE_THROUGH)
        vv.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); vv.SetWidth(mm(0.5)); vv.SetDrill(mm(0.25)); vv.SetNet(net)
        b2.Add(vv); nv += 1
pcbnew.SaveBoard(PCB, b2)
print("imported", nt, "tracks", nv, "vias for", sorted(NETS))
