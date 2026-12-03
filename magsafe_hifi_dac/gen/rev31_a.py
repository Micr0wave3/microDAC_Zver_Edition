"""Rev 3.1, step A: every part smaller than 0603 becomes a 0603 (resistors, capacitors, the ferrite
bead, the 80 display LEDs) and the three SOD-523 ESD diodes become SOD-323, in place (same centre,
same rotation). The old tracks still end inside the bigger pads; what they now collide with is
sorted out by the next steps.
Input: /tmp/r30_final.kicad_pcb  Output: /tmp/r31_a.kicad_pcb"""
from rev30lib import Board
from design2 import PARTS

bd = Board("/tmp/r30_final.kicad_pcb")
swapped = []
for p in PARTS:
    try:
        f = bd.fp(p["ref"])
    except KeyError:
        continue
    lib, name = p["fp"].split(":")
    if str(f.GetFPID().GetLibItemName()) != name:
        nets = {pad.GetNumber(): pad.GetNetname() for pad in f.Pads()}
        nf = bd.swap_fp(p["ref"])
        for pad in nf.Pads():                       # keep the board's net names (unconnected-... too)
            if nets.get(pad.GetNumber()):
                pad.SetNet(bd.net(nets[pad.GetNumber()]))
        swapped.append(p["ref"])
bd.save("/tmp/r31_a.kicad_pcb")
print("swapped", len(swapped))
print("courtyard overlaps:", len(bd.overlaps()))
