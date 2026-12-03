"""Give pads of one net their own via into that net's plane (GND: In1; VBUS_PHONE, VBUS_CHG, +0V9,
LED_5V: their In2 islands) when no via of the net is near and no track leaves the pad.

PLANE_NET=/+0V9 python3 plane_vias.py REF [REF ...]   (default GND; "ALL" = every part with such a pad)
For an In2 island the via must also sit inside the island, 0.4 mm in from its edge.
A pad already within 1.0 mm of a GND via is left alone (the pour joins them). Otherwise the
nearest spot 0.55-1.6 mm away that keeps 0.15 mm from other-net copper on both outer layers,
0.25 mm hole-to-hole and 0.35 mm from the board edge gets a 0.5/0.25 via and a 0.25 mm stub."""
import sys, math, os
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
NET = os.environ.get("PLANE_NET", "GND")
gnd = b.FindNet(NET)
island = None
if NET != "GND":
    polys = []
    for z in b.Zones():
        if z.GetNetname() == NET and z.GetLayer() == pcbnew.In2_Cu:
            o = z.Outline().Outline(0)
            polys.append(Polygon([(L(o.CPoint(k).x) - OX, L(o.CPoint(k).y) - OY) for k in range(o.PointCount())]))
    island = prep(unary_union(polys).buffer(-0.4))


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
        if p.GetNetname() == NET:
            continue
        for lay in obs:
            if p.IsOnLayer(lay):
                obs[lay].append(pad_poly(p))
gvias = []
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        c = xy(t.GetPosition())
        holes.append((c, L(t.GetDrill()) / 2))
        if t.GetNetname() == NET:
            gvias.append(c)
        else:
            for lay in obs:
                obs[lay].append(Point(c).buffer(L(t.GetWidth()) / 2))
    elif t.GetNetname() != NET and t.GetLayer() in obs:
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
refs = sys.argv[1:]
if refs == ["ALL"]:
    refs = sorted({f.GetReference() for f in b.GetFootprints() for p in f.Pads() if p.GetNetname() == NET})
ntracks = [t for t in b.GetTracks() if t.GetClass() != "PCB_VIA" and t.GetNetname() == NET]
for ref in refs:
    fp = b.FindFootprintByReference(ref)
    for p in fp.Pads():
        if p.GetNetname() != NET or not p.IsOnLayer(pcbnew.F_Cu) or p.GetDrillSize().x > 0:
            continue
        c = xy(p.GetPosition())
        if any(math.dist(c, g) < 1.0 for g in gvias):
            continue
        if NET != "GND" and any(p.HitTest(t.GetStart()) or p.HitTest(t.GetEnd()) for t in ntracks):
            continue
        best = None
        for r in [0.55 + 0.05 * k for k in range(22)]:
            for a in range(0, 360, 10):
                q = (c[0] + r * math.cos(math.radians(a)), c[1] + r * math.sin(math.radians(a)))
                pt = Point(q)
                if not inside.contains(pt) or via_block[pcbnew.F_Cu].contains(pt) or via_block[pcbnew.B_Cu].contains(pt):
                    continue
                if island is not None and not island.contains(pt):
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
print(NET, "vias added:", added)
