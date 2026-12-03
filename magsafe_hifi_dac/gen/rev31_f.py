"""Rev 3.1, step F: spot repairs after Freerouting (input /tmp/r31_e, output /tmp/r31_f).

- U9: the three short stubs from the core-supply pins onto the centre paddle (lost in the rip-up)
- the FB_1V8 / +5V lines Freerouting laid across the old +1V8_D line at the buck go again
- D5 moves 0.45 mm up so its HP_L pad clears the HP_R line
- R45 moves out from between HP_L and HP_R to the free spot left of them (its two lines go again)
- slivers of track a few microns long go
The maze router then does what is open."""
import shutil
import pcbnew
from rev30lib import Board
from rev31lib import prune
from pcblib import P

SRC, DST = "/tmp/r31_e.kicad_pcb", "/tmp/r31_f.kicad_pcb"
bd = Board(SRC)
b = bd.b
L = pcbnew.ToMM


def xy(v):
    return (round(L(v.x) - 100, 3), round(L(v.y) - 50, 3))


# 1. U9 stubs (as rev 3.0)
bd.T("/+0V9", pcbnew.F_Cu, [(27.2, 71.4), (27.9, 71.4)], w=0.2)
bd.T("/+0V9", pcbnew.F_Cu, [(27.2, 74.6), (27.9, 74.6)], w=0.2)
bd.T("/+0V9", pcbnew.F_Cu, [(32.1, 69.7), (32.1, 70.4)], w=0.2)

# 2. lines crossing the +1V8_D line at the 1.8 V buck
kill = []
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA" or t.IsLocked():
        continue
    (x1, y1), (x2, y2) = xy(t.GetStart()), xy(t.GetEnd())
    if t.GetNetname() == "/FB_1V8" and 45.9 < min(x1, x2) and max(x1, x2) < 47.2 and 59.8 < min(y1, y2) and max(y1, y2) < 62.1:
        kill.append(t)
    if t.GetNetname() == "/+5V" and 46.9 < min(x1, x2) and max(x1, x2) < 49.2 and 57.8 < min(y1, y2) and max(y1, y2) < 64.0:
        kill.append(t)
    if t.GetLength() < pcbnew.FromMM(0.03):
        kill.append(t)
for t in set(kill):
    b.Delete(t)
print("deleted", len(set(kill)))

# 3. D5 up
d5 = bd.fp("D5")
d5.SetPosition(P(15.5, 37.15))

# 4. R45 to the free strip left of the headphone lines, vertical, HP_MIC pad at the bottom
print("ripped", bd.rip_from_pads(["R45"]))
r45 = bd.fp("R45")
r45.SetPosition(P(12.6, 45.0))
for rot in (90, 270):
    r45.SetOrientationDegrees(rot)
    if bd.padxy("R45", "2")[1] > 45.0:
        break
print("R45 pads", bd.padxy("R45", "1"), bd.padxy("R45", "2"))
bd.T("/HP_MIC", pcbnew.F_Cu, [bd.padxy("R45", "2"), (12.0, 46.4), (12.0, 47.0)], w=0.2)
print("pruned", prune(b))
bd.save(DST)
shutil.copy("/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pro", DST.replace(".kicad_pcb", ".kicad_pro"))
