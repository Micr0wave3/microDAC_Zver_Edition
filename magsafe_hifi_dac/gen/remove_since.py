"""remove_since.py SNAPSHOT NET [NET...]: delete the tracks/vias of NET that are not in SNAPSHOT (by UUID)."""
import sys, pcbnew
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
snap = {t.m_Uuid.AsString() for t in pcbnew.LoadBoard(sys.argv[1]).GetTracks()}
b = pcbnew.LoadBoard(PCB)
kill = {t.m_Uuid.AsString(): t for t in b.GetTracks() if t.GetNetname() in sys.argv[2:] and t.m_Uuid.AsString() not in snap}
for t in list(kill.values()):
    b.Delete(t)
pcbnew.SaveBoard(PCB, b); print("removed", len(kill), "new items of", sys.argv[2:])
