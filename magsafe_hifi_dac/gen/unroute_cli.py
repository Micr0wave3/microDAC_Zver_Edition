"""python3 unroute_cli.py NET [NET...]: remove all routing (locked too) of the given nets."""
import sys
import pcbnew
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB); n = 0
for t in list(b.GetTracks()):
    if t.GetNetname() in sys.argv[1:]:
        b.Remove(t); n += 1
pcbnew.SaveBoard(PCB, b); print("removed", n)
