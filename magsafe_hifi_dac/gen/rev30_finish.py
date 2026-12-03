"""Rev 3.0, step J (after rev30_silk.py and sync_board.py): the three ground pads the F.Cu pour can
only reach with starved thermal spokes get a solid connection, then the zones are refilled.
Input / output: the board on the project path."""
import pcbnew
from rev30lib import Board

bd = Board()
b = bd.b
for ref, num in (("J3", "7"), ("J3", "9"), ("C64", "2")):
    for p in [q for q in bd.fp(ref).Pads() if q.GetNumber() == num]:
        p.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
bd.save()
print("solid ground pads set, zones filled")
