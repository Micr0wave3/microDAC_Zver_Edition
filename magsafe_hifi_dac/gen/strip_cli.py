"""python3 strip_cli.py <in.kicad_pcb> <out.kicad_pcb>: remove all unlocked tracks and vias."""
import sys
import pcbnew
b = pcbnew.LoadBoard(sys.argv[1])
n = 0
for t in list(b.GetTracks()):
    if not t.IsLocked():
        b.Remove(t); n += 1
pcbnew.SaveBoard(sys.argv[2], b)
print("removed", n)
