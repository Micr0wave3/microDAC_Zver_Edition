"""Rev 3.1: the CS43131's FILT+ line again.

FILT+ (pin 5) runs to C45 under C54's +1V8_A pad, as in rev 3.0; the 0603 C54 reached 0.4 mm
further down and closed that gap. C54 moves 0.45 mm up and U6 (with its lines) 0.25 mm up to make
room; Freerouting's I2C_SCL via and the +1V8_DAC via that sat in FILT+'s way go and are laid
again by the maze router; rev 3.0's I2C_SCL copper returns where it fits.
python3 rev31_dac.py SRC DST"""
import sys, shutil
import pcbnew
from shapely.geometry import Point, box
from rev30lib import Board
from rev31lib import prune, PRO
from pcblib import P

SRC, DST = sys.argv[1], sys.argv[2]
shutil.copy(PRO, SRC.replace(".kicad_pcb", ".kicad_pro"))
bd = Board(SRC)
b = bd.b
L = pcbnew.ToMM


def xy(v):
    return (round(L(v.x) - 100, 2), round(L(v.y) - 50, 2))


SCL_KILL = {((25.14, 39.56), (25.09, 38.11)), ((25.09, 38.11), (24.64, 37.26)), ((24.64, 37.26), (19.49, 37.11)),
            ((19.49, 37.11), (19.39, 37.16)), ((19.39, 37.16), (15.54, 41.11))}
STUBS = {((23.8, 37.39), (23.8, 37.69)), ((23.78, 37.37), (23.8, 37.39))}
dac_box = box(22.4, 35.4, 27.4, 39.3)
n = 0
for t in list(b.GetTracks()):
    net = t.GetNetname()
    if t.GetClass() == "PCB_VIA":
        p = xy(t.GetPosition())
        if (net == "/I2C_SCL" and p == (24.64, 37.26)) or (net == "GND" and p == (23.2, 36.56)) or (net == "/+1V8_DAC" and dac_box.contains(Point(p))):
            b.Delete(t); n += 1
        continue
    a, z = xy(t.GetStart()), xy(t.GetEnd())
    if net == "/I2C_SCL" and ((a, z) in SCL_KILL or (z, a) in SCL_KILL):
        b.Delete(t); n += 1
    elif net == "/+1V8_A" and ((a, z) in STUBS or (z, a) in STUBS):
        b.Delete(t); n += 1
    elif net == "/+1V8_DAC" and (dac_box.contains(Point(a)) or dac_box.contains(Point(z))):
        b.Delete(t); n += 1
print("deleted", n, "pruned", prune(b))
# U6 0.25 mm up: its pin-1 and pin-3 pads still hold their line ends; the +5V jumper round pin 2
# is redrawn clear of the pad, the ground stub follows pin 2
bd.fp("U6").SetPosition(P(22.0, 33.25))
U6_OLD = {((21.12, 32.55), (20.86, 32.55)), ((21.78, 33.22), (21.12, 32.55)), ((21.78, 33.84), (21.78, 33.22)),
          ((21.17, 34.45), (21.78, 33.84)), ((20.86, 34.45), (21.17, 34.45)), ((23.91, 33.32), (23.14, 32.55))}
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_VIA":
        continue
    a, z = xy(t.GetStart()), xy(t.GetEnd())
    if (a, z) in U6_OLD or (z, a) in U6_OLD:
        b.Delete(t)
    elif t.GetNetname() == "GND" and (a, z) == ((20.86, 33.5), (19.75, 33.5)):
        t.SetStart(P(20.86, 33.25))
bd.T("/+5V", pcbnew.F_Cu, [(20.86, 32.3), (21.85, 32.3), (21.85, 34.2), (20.86, 34.2)], w=0.2)
bd.fp("C54").SetPosition(P(23.8, 36.46))
print("C54 pads", bd.padxy("C54", "1"), bd.padxy("C54", "2"), "overlaps", bd.overlaps(["C54", "U6"]))
bd.T("/FILT_P", pcbnew.F_Cu, [(22.2, 39.56), (22.2, 38.72), (22.97, 37.95), (24.45, 37.95), (25.25, 37.15)], w=0.2)
# +1V8_DAC (pin 4) runs up between FILT+ and the SDIN via, then drops to the back at (24.75, 38.3);
# SDIN (pin 2) drops straight above its pin, as in rev 3.0, and runs left in the back-side lane
for t in list(b.GetTracks()):
    if t.GetNetname() == "/DAC_SDIN" and not t.IsLocked():
        b.Delete(t)
bd.T("/+1V8_DAC", pcbnew.F_Cu, [(22.6, 39.56), (22.6, 38.85), (23.15, 38.3), (24.75, 38.3)], w=0.2)
bd.V("/+1V8_DAC", (24.75, 38.3), d=0.45, drill=0.2)
bd.T("/DAC_SDIN", pcbnew.F_Cu, [(23.4, 39.56), (23.4, 38.77)], w=0.15)
bd.V("/DAC_SDIN", (23.4, 38.77), d=0.45, drill=0.2)
bd.save(DST)
shutil.copy(PRO, DST.replace(".kicad_pcb", ".kicad_pro"))
