"""Rev 3.1: the headset ADC (U17) corner, placed again by hand.

The automatic placement had pushed U17's decoupling 4-5 mm away and boxed in its I2C pins.
Here, as in rev 3.0, the VREF and AREG capacitors (C90, C86) lie in one row straight above the
pins they serve (horizontal 0603s fit the 2.9 mm between U5 and U17), the DREG capacitor C88
lies right beside its pin with the I2C pins free to run east under it, C56 takes C86's old spot
next to U5's output and C9 moves to the free spot below C15.
Everything the new positions hit is ripped up; the maze router lays it again.
python3 rev31_u17.py SRC DST"""
import sys, shutil
import pcbnew
from rev30lib import Board
from rev31lib import clash_rip, prune, PRO
from pcblib import P

SRC, DST = sys.argv[1], sys.argv[2]
shutil.copy(PRO, SRC.replace(".kicad_pcb", ".kicad_pro"))     # the board's net classes live there
bd = Board(SRC)
b = bd.b
MOVES = {"C90": (18.4, 52.64, 180), "C86": (21.36, 52.64, 0), "C88": (22.9, 55.4, 0),
         "C56": (22.58, 49.62, 270), "C9": (24.9, 57.9, 0)}
print("ripped", bd.rip_from_pads(list(MOVES)))
for ref, (x, y, rot) in MOVES.items():
    f = bd.fp(ref)
    f.SetPosition(P(x, y))
    if rot is not None:
        f.SetOrientationDegrees(rot)
for ref in MOVES:
    print(ref, [(p.GetNetname(), bd.padxy(ref, p.GetNumber())) for p in bd.fp(ref).Pads()])
ov = bd.overlaps(list(MOVES))
print("courtyard overlaps:", ov)
print("pruned", prune(b))
clash_rip(b)
bd.save(DST)
shutil.copy(PRO, DST.replace(".kicad_pcb", ".kicad_pro"))
