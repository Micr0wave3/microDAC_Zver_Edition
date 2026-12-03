"""python3 ripup_cli.py NET [NET...]: remove the routing of the given nets (locked pre-routes kept)."""
import sys
import pcbnew
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
n = 0
for t in list(b.GetTracks()):
    if t.GetNetname() in sys.argv[1:] and not t.IsLocked():
        b.Remove(t); n += 1
pcbnew.SaveBoard(PCB, b)
print("ripped", n)
