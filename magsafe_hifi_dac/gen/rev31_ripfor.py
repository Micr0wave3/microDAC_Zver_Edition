"""Rev 3.1: make room for rev 3.0's route of the given nets.

Autorouted copper (unlocked) of other nets that lies in the corridor of a target net's rev 3.0
route is ripped up (then pruned); the target's rev 3.0 copper is put back where nothing locked or
no pad is in the way; what is left open (the ripped nets included) goes to the maze router.
python3 rev31_ripfor.py SRC DST net1,net2,..."""
import sys, shutil
import pcbnew
from shapely.geometry import Point, LineString, Polygon
from shapely.ops import unary_union
from shapely.prepared import prep
from rev30lib import Board
from rev31lib import prune, PRO

SRC, DST, NETS = sys.argv[1], sys.argv[2], sys.argv[3].split(",")
shutil.copy(PRO, SRC.replace(".kicad_pcb", ".kicad_pro"))
bd = Board(SRC)
b = bd.b
L = pcbnew.ToMM
CLR = 0.16
LAY = {pcbnew.F_Cu: "F", pcbnew.B_Cu: "B"}


def xy(v):
    return (L(v.x) - 100, L(v.y) - 50)


old = pcbnew.LoadBoard("/tmp/r30_final.kicad_pcb")
corr = {"F": [], "B": []}
for t in old.GetTracks():
    if t.GetNetname() not in NETS:
        continue
    if t.GetClass() == "PCB_VIA":
        g = Point(xy(t.GetPosition())).buffer(L(t.GetWidth()) / 2 + CLR)
        corr["F"].append((g, t.GetNetname())); corr["B"].append((g, t.GetNetname()))
    else:
        corr[LAY[t.GetLayer()]].append((LineString([xy(t.GetStart()), xy(t.GetEnd())]).buffer(L(t.GetWidth()) / 2 + CLR),
                                        t.GetNetname()))
victims = {}
for t in list(b.GetTracks()):
    n = t.GetNetname()
    if t.IsLocked() or n in NETS or n == "GND" and t.GetClass() != "PCB_VIA":
        continue
    if t.GetClass() == "PCB_VIA":
        g = Point(xy(t.GetPosition())).buffer(L(t.GetWidth()) / 2)
        hit = any(c.intersects(g) for lay in corr for c, _ in corr[lay])
    else:
        g = LineString([xy(t.GetStart()), xy(t.GetEnd())]).buffer(L(t.GetWidth()) / 2)
        hit = any(c.intersects(g) for c, _ in corr[LAY[t.GetLayer()]])
    if hit:
        victims[n] = victims.get(n, 0) + 1
        b.Delete(t)
print("ripped autorouted copper:", victims)
# the targets' own autorouted copper goes too, so rev 3.0's can come back clean
for t in list(b.GetTracks()):
    if t.GetNetname() in NETS and not t.IsLocked():
        b.Delete(t)
print("pruned", prune(b))
bd.save(DST)
shutil.copy(PRO, DST.replace(".kicad_pcb", ".kicad_pro"))
