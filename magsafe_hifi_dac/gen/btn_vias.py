"""Rev 2.3, step 5: vias at the ends of the escape lanes and next to each pull-up pad 1
(in the gap west of the pad, with a short F.Cu hop), so the back-layer runs go via to via."""
import pcbnew
from pcblib import OX, OY, P, mm
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM
def via(net, x, y):
    v = pcbnew.PCB_VIA(b); v.SetPosition(P(x, y)); v.SetViaType(pcbnew.VIATYPE_THROUGH)
    v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetWidth(mm(0.5)); v.SetDrill(mm(0.25))
    v.SetNet(b.FindNet(net)); v.SetLocked(True); b.Add(v)
def trk(net, u, w):
    t = pcbnew.PCB_TRACK(b); t.SetStart(P(*u[0])); t.SetEnd(P(*u[1])); t.SetLayer(pcbnew.F_Cu)
    t.SetWidth(mm(w)); t.SetNet(b.FindNet(net)); t.SetLocked(True); b.Add(t)
ends = {}
for t in b.GetTracks():
    n = t.GetNetname()
    if n.startswith("/BTN_") and t.GetClass() == "PCB_TRACK":
        for q in (t.GetStart(), t.GetEnd()):
            x, y = round(L(q.x) - OX, 3), round(L(q.y) - OY, 3)
            if x > 37 and y > 62:
                ends[n] = (x, y)
rows = {}
for ref in ("R27", "R28", "R29", "R30", "R31"):
    for pd in b.FindFootprintByReference(ref).Pads():
        if pd.GetNumber() == "1":
            rows[pd.GetNetname()] = (round(L(pd.GetPosition().x) - OX, 3), round(L(pd.GetPosition().y) - OY, 3))
out = {}
for n in sorted(ends):
    via(n, *ends[n])
    px, py = rows[n]
    via(n, px - 0.8, py); trk(n, ((px - 0.8, py), (px, py)), 0.15)
    out[n] = (ends[n], (round(px - 0.8, 3), py))
pcbnew.SaveBoard(PCB, b)
for n, v in out.items():
    print(n, "lane via", v[0], "row via", v[1])
