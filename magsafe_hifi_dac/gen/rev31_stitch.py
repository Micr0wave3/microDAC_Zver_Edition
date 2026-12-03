"""Rev 3.1: ground stitching vias on a staggered 4 mm grid wherever the board is free.

Existing ground vias stay; a new one goes where nothing else is within reach: 0.6 mm round
courtyards, 0.8 mm round pads, 0.5 mm round tracks, 1.0 mm round other vias; not in the In2
islands (0.9 V core, VBUS_PHONE, VBUS_CHG, LED_5V stay solid), not under the case's lid bosses,
at least 1.2 mm inside the outline. Then the zones are refilled.
python3 rev31_stitch.py BOARD"""
import sys, shutil
import pcbnew
from shapely.geometry import Point, LineString, Polygon, box
from shapely.ops import unary_union
from shapely.prepared import prep
from pcblib import P, mm, board_polygon
from rev31lib import PRO

PCB = sys.argv[1]
shutil.copy(PRO, PCB.replace(".kicad_pcb", ".kicad_pro"))
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM
gnd = b.FindNet("GND")
HOLES = [(4.5, 4.5), (59.5, 4.5), (14.6, 80.4), (59.5, 90.5)]


def xy(v):
    return (L(v.x) - 100, L(v.y) - 50)


def poly(sh):
    o = sh.Outline(0)
    return Polygon([xy(o.CPoint(k)) for k in range(o.PointCount())])


obs = [Point(h).buffer(3.0) for h in HOLES]
for f in b.GetFootprints():
    cy = f.GetCourtyard(pcbnew.F_CrtYd)
    if cy.OutlineCount():
        obs.append(poly(cy).buffer(0.6))
    for p in f.Pads():
        obs.append(poly(p.GetEffectivePolygon()).buffer(0.8))
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        obs.append(Point(xy(t.GetPosition())).buffer(1.0))
    else:
        obs.append(LineString([xy(t.GetStart()), xy(t.GetEnd())]).buffer(L(t.GetWidth()) / 2 + 0.5))
for z in b.Zones():
    if z.GetIsRuleArea() or (z.GetLayer() == pcbnew.In2_Cu and z.GetNetname() != "GND"):
        obs.append(poly(z.Outline()).buffer(0.5))
blocked = prep(unary_union(obs))
inner = prep(board_polygon().buffer(-1.2))
added = 0
step = 4.0
row = 0
y = 3.0
while y < 94:
    x = 3.0 if row % 2 == 0 else 3.0 + step / 2
    while x < 63:
        p = Point(x, y)
        if inner.contains(p) and not blocked.intersects(p.buffer(0.3)):
            v = pcbnew.PCB_VIA(b)
            v.SetPosition(P(x, y)); v.SetViaType(pcbnew.VIATYPE_THROUGH)
            v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
            v.SetWidth(mm(0.6)); v.SetDrill(mm(0.3)); v.SetNet(gnd)
            b.Add(v); added += 1
        x += step
    y += step * 0.866
    row += 1
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(PCB, b)
shutil.copy(PRO, PCB.replace(".kicad_pcb", ".kicad_pro"))
print("stitching vias added:", added)
