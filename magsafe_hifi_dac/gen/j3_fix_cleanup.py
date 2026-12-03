"""Rev 2.3, step 1b: remove GND vias sitting in J3's (new) signal pads and the dangling +1V8_D stub."""
import pcbnew
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
j3 = b.FindFootprintByReference("J3")
sig = [p for p in j3.Pads() if p.GetNetname() not in ("GND",) and not p.GetNetname().startswith("unconnected")] + \
      [p for p in j3.Pads() if p.GetNumber() == "20"]
kill = {}
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA" and t.GetNetname() == "GND":
        for p in sig:
            if p.GetEffectivePolygon().Collide(t.GetPosition(), int(t.GetWidth() / 2) + pcbnew.FromMM(0.2)):
                kill[t.m_Uuid.AsString()] = t
# dangling +1V8_D stubs near J3: an end touching nothing
items = [t for t in b.GetTracks() if t.GetNetname() == "/+1V8_D"]
pads = [p for fp in b.GetFootprints() for p in fp.Pads() if p.GetNetname() == "/+1V8_D"]
def touches(pt, me):
    if any(p.HitTest(pt) for p in pads):
        return True
    for u in items:
        if u.m_Uuid.AsString() == me:
            continue
        if u.GetClass() == "PCB_VIA":
            if (u.GetPosition() - pt).EuclideanNorm() < u.GetWidth() / 2:
                return True
        elif u.HitTest(pt, 1000):
            return True
    return False
jb = j3.GetBoundingBox(); jb.Inflate(pcbnew.FromMM(4))
for t in items:
    if t.GetClass() == "PCB_TRACK" and (jb.Contains(t.GetStart()) or jb.Contains(t.GetEnd())):
        if not touches(t.GetStart(), t.m_Uuid.AsString()) or not touches(t.GetEnd(), t.m_Uuid.AsString()):
            kill[t.m_Uuid.AsString()] = t
print("removing:", [(t.GetClass(), t.GetNetname()) for t in kill.values()])
for t in list(kill.values()):
    b.Delete(t)
pcbnew.SaveBoard(PCB, b)
