"""Rev 3.1, last step (after rev31_silk.py and sync_board.py): the ground pads the F.Cu pour can only
reach with starved thermal spokes get a solid connection (each also has its own via to the planes),
then the zones are refilled. Input / output: the board on the project path."""
import shutil
import pcbnew
from rev30lib import Board
from rev31lib import PRO

bd = Board()
b = bd.b
SOLID = [("C31", "2"), ("C90", "2"), ("X1", "2"), ("C34", "2"), ("C26", "2"), ("U15", "2"), ("C38", "2"), ("C55", "2"),
         ("C23", "2")]                                   # rev 3.2: KiCad 10 found C23 starved too
for ref, num in SOLID:
    for p in [q for q in bd.fp(ref).Pads() if q.GetNumber() == num]:
        p.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
bd.save()
print("solid ground pads set:", len(SOLID), "| zones filled")
