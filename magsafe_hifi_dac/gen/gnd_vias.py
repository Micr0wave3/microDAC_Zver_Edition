"""Give GND pads of the listed parts their own via to the In1 ground plane when no GND via is near.

python3 gnd_vias.py REF [REF ...]
A pad already within 1.0 mm of a GND via is left alone (the pour joins them). Otherwise the
nearest spot 0.55-1.6 mm away that keeps 0.15 mm from other-net copper on both outer layers,
0.25 mm hole-to-hole and 0.35 mm from the board edge gets a 0.5/0.25 via and a 0.25 mm stub."""
import sys, math
import pcbnew
from shapely.geometry import Point, LineString, Polygon
from shapely.ops import unary_union
from shapely.prepared import prep
from pcblib import OX, OY, P, mm, board_polygon
from design2 import PROJECT

import os
PCB = os.environ.get("MAZE_PCB", "/home/claude/%s/%s.kicad_pcb" % (PROJECT, PROJECT))
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM
CLR, VD, VDR, W = 0.15, 0.5, 0.25, 0.25
gnd = b.FindNet("GND")


def xy(v):
    return (L(v.x) - OX, L(v.y) - OY)


def pad_poly(p):
    sh = p.GetEffectivePolygon(); o = sh.Outline(0)
    pts = [xy(o.CPoint(k)) for k in range(o.PointCount())]
    return Polygon(pts) if len(pts) >= 3 else Point(xy(p.GetPosition())).buffer(0.3)


obs = {pcbnew.F_Cu: [], pcbnew.B_Cu: []}
holes = []
for fp in b.GetFootprints():
    for p in fp.Pads():
        if p.GetDrillSize().x > 0:
            holes.append((xy(p.GetPosition()), L(p.GetDrillSize().x) / 2))
        if p.GetNetname() == "GND":
            continue
        for lay in obs:
            if p.IsOnLayer(lay):
                obs[lay].append(pad_poly(p))
gvias = []
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        c = xy(t.GetPosition())
        holes.append((c, L(t.GetDrill()) / 2))
        if t.GetNetname() == "GND":
            gvias.append(c)
        else:
            for lay in obs:
                obs[lay].append(Point(c).buffer(L(t.GetWidth()) / 2))
    elif t.GetNetname() != "GND" and t.GetLayer() in obs:
        obs[t.GetLayer()].append(LineString([xy(t.GetStart()), xy(t.GetEnd())]).buffer(L(t.GetWidth()) / 2))
for z in b.Zones():
    if z.GetIsRuleArea() and z.GetDoNotAllowVias():
        o = z.Outline().Outline(0)
        poly = Polygon([xy(o.CPoint(k)) for k in range(o.PointCount())])
        for lay in obs:
            obs[lay].append(poly)
via_block = {lay: prep(unary_union(v).buffer(CLR + VD / 2)) for lay, v in obs.items()}
trk_block = prep(unary_union(obs[pcbnew.F_Cu]).buffer(CLR + W / 2))
inside = prep(board_polygon(0.35 + VD / 2))

added = 0
for ref in sys.argv[1:]:
    fp = b.FindFootprintByReference(ref)
    for p in fp.Pads():
        if p.GetNetname() != "GND" or not p.IsOnLayer(pcbnew.F_Cu):
            continue
        c = xy(p.GetPosition())
        if any(math.dist(c, g) < 1.0 for g in gvias):
            continue
        best = None
        for r in [0.55 + 0.05 * k for k in range(22)]:
            for a in range(0, 360, 10):
                q = (c[0] + r * math.cos(math.radians(a)), c[1] + r * math.sin(math.radians(a)))
                pt = Point(q)
                if not inside.contains(pt) or via_block[pcbnew.F_Cu].contains(pt) or via_block[pcbnew.B_Cu].contains(pt):
                    continue
                if any(math.dist(q, h) < hr + VDR + 0.25 for h, hr in holes):
                    continue
                stub = LineString([c, q]).difference(pad_poly(p))
                if not stub.is_empty and trk_block.intersects(stub):
                    continue
                best = q
                break
            if best:
                break
        if best is None:
            print("  no via spot for", ref, p.GetNumber())
            continue
        v = pcbnew.PCB_VIA(b); v.SetPosition(P(*best)); v.SetViaType(pcbnew.VIATYPE_THROUGH)
        v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetWidth(mm(VD)); v.SetDrill(mm(VDR)); v.SetNet(gnd); b.Add(v)
        t = pcbnew.PCB_TRACK(b); t.SetStart(p.GetPosition()); t.SetEnd(P(*best)); t.SetLayer(pcbnew.F_Cu)
        t.SetWidth(mm(W)); t.SetNet(gnd); b.Add(t)
        gvias.append(best); holes.append((best, VDR)); added += 1
        for lay in obs:
            obs[lay].append(Point(best).buffer(VD / 2))
        print("  %s.%s -> via at (%.2f, %.2f)" % (ref, p.GetNumber(), best[0], best[1]))
pcbnew.SaveBoard(PCB, b)
print("GND vias added:", added)
