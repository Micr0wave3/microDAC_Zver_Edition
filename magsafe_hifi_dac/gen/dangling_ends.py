"""Print each net's loose track ends (point, layer): where a re-route has to start."""
import sys, pcbnew
from pcblib import OX, OY
b = pcbnew.LoadBoard(sys.argv[1] if len(sys.argv) > 1 and sys.argv[1].endswith(".kicad_pcb") else "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb")
nets = [a for a in sys.argv[1:] if not a.endswith(".kicad_pcb")]
for n in nets:
    items = [t for t in b.GetTracks() if t.GetNetname() == n]
    pads = [p for fp in b.GetFootprints() for p in fp.Pads() if p.GetNetname() == n]
    def connected(pt, me, layer):
        for p in pads:
            if p.IsOnLayer(layer) and p.HitTest(pt): return True
        for u in items:
            if u.m_Uuid.AsString() == me: continue
            if u.GetClass() == "PCB_VIA":
                if (u.GetPosition() - pt).EuclideanNorm() <= u.GetWidth() / 2: return True
            elif u.GetLayer() == layer and (u.HitTest(pt, 2000)):
                return True
        return False
    ends = []
    for t in items:
        if t.GetClass() == "PCB_VIA":
            others = [u for u in items if u.GetClass() != "PCB_VIA" and (u.GetStart() == t.GetPosition() or u.GetEnd() == t.GetPosition() or u.HitTest(t.GetPosition(), 2000))]
            if len(others) <= 1 and not any(p.HitTest(t.GetPosition()) for p in pads):
                ends.append(("via", pcbnew.ToMM(t.GetPosition().x) - OX, pcbnew.ToMM(t.GetPosition().y) - OY, len(others)))
            continue
        for pt in (t.GetStart(), t.GetEnd()):
            if not connected(pt, t.m_Uuid.AsString(), t.GetLayer()):
                ends.append(("F" if t.GetLayer() == pcbnew.F_Cu else "B", pcbnew.ToMM(pt.x) - OX, pcbnew.ToMM(pt.y) - OY))
    print(n, [(e[0], round(e[1], 3), round(e[2], 3)) + tuple(e[3:]) for e in ends])
