"""Rev 2.3, step 2: bring back the rev 2.2 routes of the J3 signal nets (they were good), minus
the short F.Cu stubs that dropped into the old odd-row pads. Each route then ends at a via in the
gap between J3's rows; j3 routes are finished from there to the new even-row pads."""
import sys, pcbnew
SRC = "/tmp/fr/board22_before_rev23.kicad_pcb"
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
NETS = ["/TMS", "/TCK", "/TDO", "/TDI", "/XL_DN0", "/XL_DN1", "/XL_UP0", "/XL_UP1", "/RST_N"]
src = pcbnew.LoadBoard(SRC)
b = pcbnew.LoadBoard(PCB)
have = {t.m_Uuid.AsString() for t in b.GetTracks()}
j3s = src.FindFootprintByReference("J3")
odd = [p for p in j3s.Pads() if int(p.GetNumber()) % 2 == 1]
n_add, n_skip = 0, 0
for t in src.GetTracks():
    if t.GetNetname() not in NETS or t.m_Uuid.AsString() in have:
        continue
    if t.GetClass() == "PCB_TRACK" and t.GetLayer() == pcbnew.F_Cu and any(p.HitTest(t.GetStart()) or p.HitTest(t.GetEnd()) for p in odd):
        n_skip += 1; continue
    net = b.FindNet(t.GetNetname())
    if t.GetClass() == "PCB_VIA":
        v = pcbnew.PCB_VIA(b); v.SetPosition(t.GetPosition()); v.SetViaType(pcbnew.VIATYPE_THROUGH)
        v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetWidth(t.GetWidth()); v.SetDrill(t.GetDrillValue())
        v.SetNet(net); v.SetLocked(t.IsLocked()); b.Add(v)
    else:
        u = pcbnew.PCB_TRACK(b); u.SetStart(t.GetStart()); u.SetEnd(t.GetEnd()); u.SetLayer(t.GetLayer())
        u.SetWidth(t.GetWidth()); u.SetNet(net); u.SetLocked(t.IsLocked()); b.Add(u)
    n_add += 1
pcbnew.SaveBoard(PCB, b)
# report the via nearest J3 for each net: where the new stub starts
jb = j3s.GetBoundingBox()
from pcblib import OX, OY
for n in NETS:
    vs = [t for t in src.GetTracks() if t.GetNetname() == n and t.GetClass() == "PCB_VIA"]
    best = min(vs, key=lambda v: abs(pcbnew.ToMM(v.GetPosition().y) - 89.0 - OY) + abs(pcbnew.ToMM(v.GetPosition().x) - pcbnew.ToMM(jb.Centre().x)) * 0.2)
    print("END", n, "%.3f,%.3f" % (pcbnew.ToMM(best.GetPosition().x) - OX, pcbnew.ToMM(best.GetPosition().y) - OY))
print("restored", n_add, "items, skipped", n_skip, "old pad stubs")
