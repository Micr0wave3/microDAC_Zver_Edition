"""Stitching vias, connector silk trim, zone fill, DRC."""
import sys, re, math
import pcbnew
from shapely.geometry import Point, LineString, box, Polygon
from shapely.ops import unary_union
from pcblib import OX, OY, BW, BH, L, P, mm, rounded_rect_poly

PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"

# ---- remove previous stitching vias (unlocked GND vias) in a separate process: after
# BOARD.Remove() the SWIG wrappers of this pcbnew build stop working for the rest of the process
import subprocess
subprocess.run([sys.executable, "-c", """
import pcbnew
b = pcbnew.LoadBoard(%r)
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_VIA" and t.GetNetname() == "GND" and not t.IsLocked():
        b.Remove(t)
pcbnew.SaveBoard(%r, b)
""" % (PCB, PCB)], check=True, capture_output=True)

board = pcbnew.LoadBoard(PCB)
gnd = board.FindNet("GND")
for fp in board.GetFootprints():
    if fp.GetReference() in ("U13", "Y1"):
        fp.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

# ---- stitching vias on a grid wherever nothing else is
obs = []
def bbox_poly(bb, grow):
    return box(pcbnew.ToMM(bb.GetLeft()) - OX - grow, pcbnew.ToMM(bb.GetTop()) - OY - grow,
               pcbnew.ToMM(bb.GetRight()) - OX + grow, pcbnew.ToMM(bb.GetBottom()) - OY + grow)
for fp in board.GetFootprints():
    obs.append(bbox_poly(fp.GetBoundingBox(False, False), 0.6))
    for pd in fp.Pads():
        obs.append(bbox_poly(pd.GetBoundingBox(), 0.8))
for t in board.GetTracks():
    if t.GetClass() == "PCB_VIA":
        obs.append(Point(L(t.GetPosition())).buffer(1.0))
    else:
        obs.append(LineString([L(t.GetStart()), L(t.GetEnd())]).buffer(pcbnew.ToMM(t.GetWidth()) / 2 + 0.5))
for z in board.Zones():
    if z.GetIsRuleArea() and z.GetDoNotAllowVias():
        bb = z.GetBoundingBox(); obs.append(bbox_poly(bb, 0.5))
for d in board.GetDrawings():
    pass
# keep the 0.9 V core pour on In2 solid: no stitching through it
for z in board.Zones():
    if z.GetZoneName() == "CORE_0V9":
        ol = z.Outline().Outline(0)
        obs.append(Polygon([L(ol.CPoint(i)) for i in range(ol.PointCount())]).buffer(0.5))
        break
else:
    raise SystemExit("core zone CORE_0V9 not found")
obs_u = unary_union(obs)
inner = Polygon(rounded_rect_poly(0.0)).buffer(-1.2)
added = 0
step = 4.0
y = 3.0
while y < BH - 1:
    x = 3.0 if int(y / step) % 2 == 0 else 3.0 + step / 2
    while x < BW - 1:
        p = Point(x, y)
        if inner.contains(p) and not p.buffer(0.3).intersects(obs_u):
            v = pcbnew.PCB_VIA(board)
            v.SetPosition(P(x, y)); v.SetViaType(pcbnew.VIATYPE_THROUGH)
            v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
            v.SetWidth(mm(0.6)); v.SetDrill(mm(0.3)); v.SetNet(gnd)
            board.Add(v); added += 1
        x += step
    y += step * 0.866
print("stitching vias:", added)

filler = pcbnew.ZONE_FILLER(board)
filler.Fill(board.Zones())
pcbnew.SaveBoard(PCB, board)

board = pcbnew.LoadBoard(PCB)
rpt = "/tmp/drc.rpt"
pcbnew.WriteDRCReport(board, rpt, pcbnew.EDA_UNITS_MILLIMETRES, True)
txt = open(rpt).read()
print("\n".join(l for l in txt.splitlines() if l.startswith("** Found")))
from collections import Counter
for k, v in Counter(re.findall(r"^\[(\w+)\]", txt, re.M)).most_common():
    print("  ", k, v)
