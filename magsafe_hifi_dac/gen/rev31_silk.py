"""Rev 3.1 (from rev30_silk.py): the owner's silkscreen labels placed again round the moved parts.
Every front text is taken off and fitted anew; the revision comes from design2.REV.
(Rev 3.0 notes follow.)

- old rev 2.5 front texts and the key symbols go; the back text becomes rev 3.0
- the jack's body outline that hung over the plug notch is clipped to the board (rest -> F.Fab)
- every label is fitted into a list of free regions: largest size first (down to 0.8 mm, the fab's
  legible minimum), nearest to its anchor, clear of pads (+0.15), vias, footprint silk, mounting-screw
  heads and the other labels
Input / output: the board on the project path."""
import math, re
import pcbnew
from shapely.geometry import box, Polygon, LineString, Point
from shapely.ops import unary_union
from shapely.prepared import prep
from rev30lib import Board
from pcblib import OX, OY, P, mm, text

import sys
from design2 import REV
bd = Board(sys.argv[1]) if len(sys.argv) > 1 else Board()
b = bd.b
FS, BS = pcbnew.F_SilkS, pcbnew.B_SilkS
L = pcbnew.ToMM
xy = lambda p: (L(p.x) - OX, L(p.y) - OY)

# ---------------------------------------------------------------- old silk out
OLD = {"parakhnevichDesign", "XMOS XU316//CS43131//REV2.5", "thatOneOverkillDACprojectICantName", "./EARS",
       "./CHARGE", "./INTERFACE", "./SPECTRUM", "./DBUG"}
gone = 0
for d in list(b.GetDrawings()):
    if d.GetLayer() != FS:
        continue
    if d.GetClass() == "PCB_TEXT":                  # rev 3.1: every front label is placed again
        b.Delete(d); gone += 1
    elif d.GetClass() == "PCB_SHAPE":               # rev 2.5 key symbols (+, -, |<<, >>|)
        b.Delete(d); gone += 1
for d in b.GetDrawings():
    if d.GetClass() == "PCB_TEXT" and d.IsOnLayer(pcbnew.B_SilkS):  # back text: the revision follows design2
        d.SetText(re.sub(r"rev \d+\.\d+", "rev " + REV, d.GetText()))
print("old silk removed:", gone)

# ---------------------------------------------------------------- jack outline: nothing over the notch
YE = 56.5                                           # notch edge at y 57 (x < 12), 0.5 clearance
for g in bd.fp("J2").GraphicalItems():
    if g.GetLayer() != FS or g.GetClass() == "FP_TEXT":
        continue
    (x0, y0), (x1, y1) = xy(g.GetStart()), xy(g.GetEnd())
    if min(y0, y1) >= YE - 1e-6:
        g.SetLayer(pcbnew.F_Fab)
    elif max(y0, y1) > YE:
        if y0 > YE:
            g.SetStart(P(x0, YE))
        else:
            g.SetEnd(P(x1, YE))
        g.SetLocalCoord()                           # footprint graphics are saved in local coordinates

# ---------------------------------------------------------------- what silk must not touch
def shape(g):
    w = L(g.GetWidth()) / 2 + 0.12
    s = g.GetShape()
    if s == pcbnew.SHAPE_T_SEGMENT:
        return LineString([xy(g.GetStart()), xy(g.GetEnd())]).buffer(w)
    if s == pcbnew.SHAPE_T_RECT:
        a, c = xy(g.GetStart()), xy(g.GetEnd())
        r = box(min(a[0], c[0]), min(a[1], c[1]), max(a[0], c[0]), max(a[1], c[1]))
        return r if g.IsFilled() else r.exterior.buffer(w)
    if s == pcbnew.SHAPE_T_CIRCLE:
        c, r = Point(xy(g.GetCenter())), L(g.GetRadius())
        return c.buffer(r + w) if g.IsFilled() else c.buffer(r).exterior.buffer(w)
    if s == pcbnew.SHAPE_T_POLY:
        o = g.GetPolyShape().Outline(0)
        return Polygon([xy(o.CPoint(k)) for k in range(o.PointCount())]).buffer(w)
    bb = g.GetBoundingBox()
    return box(*xy(bb.GetOrigin()), *xy(bb.GetEnd()))


keep = []
for f in b.GetFootprints():
    for p in f.Pads():
        if not (p.IsOnLayer(pcbnew.F_Cu) or p.IsOnLayer(pcbnew.F_Mask)):
            continue
        sp_ = p.GetEffectivePolygon(); o = sp_.Outline(0)
        keep.append(Polygon([xy(o.CPoint(k)) for k in range(o.PointCount())]).buffer(0.15))
    for g in f.GraphicalItems():
        if g.GetLayer() == FS and g.GetClass() != "FP_TEXT":
            keep.append(shape(g))
    if f.GetReference().startswith("H"):            # screw heads / standoffs
        keep.append(Point(xy(f.GetPosition())).buffer(2.1))
# stitching vias (GND, no track on them) don't count: the ones a label lands on are dropped afterwards
ends = set()
for t in b.GetTracks():
    if t.GetClass() != "PCB_VIA":
        for q in (xy(t.GetStart()), xy(t.GetEnd())):
            ends.add((round(q[0], 2), round(q[1], 2)))
stitch = []
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        q = xy(t.GetPosition())
        if t.GetNetname() == "GND" and (round(q[0], 2), round(q[1], 2)) not in ends:
            stitch.append(t)
        else:
            keep.append(Point(q).buffer(L(t.GetWidth()) / 2 + 0.08))
outline = Polygon([(0.5, 0.5), (63.5, 0.5), (63.5, 94.5), (12.5, 94.5), (12.5, 56.5), (0.5, 56.5)])
blocked = prep(unary_union(keep))
placed = []


def fit(s, regions, anchor, smax, smin=0.8, angles=(0,), step=0.1):
    """largest size that fits one of the regions, nearest the anchor; returns (text, size, centre)"""
    size = smax
    while size >= smin - 1e-6:
        best = None
        for ang in angles:
            t = text(b, FS, s, 0, 0, size=size, thick=0.15, angle=ang)
            bb = t.GetBoundingBox()
            (dx0, dy0), (dx1, dy1) = xy(bb.GetOrigin()), xy(bb.GetEnd())
            b.Delete(t)
            for rx0, ry0, rx1, ry1 in regions:
                nx, ny = int((rx1 - rx0 - (dx1 - dx0)) / step), int((ry1 - ry0 - (dy1 - dy0)) / step)
                for i in range(nx + 1):
                    for j in range(ny + 1):
                        x, y = rx0 - dx0 + i * step, ry0 - dy0 + j * step
                        d = math.hypot(x - anchor[0], y - anchor[1])
                        if best and d >= best[0]:
                            continue
                        r = box(x + dx0, y + dy0, x + dx1, y + dy1)
                        if not outline.contains(r) or blocked.intersects(r) or any(r.intersects(q) for q in placed):
                            continue
                        best = (d, x, y, ang, r)
        if best:
            d, x, y, ang, r = best
            t = text(b, FS, s, x, y, size=size, thick=0.15, angle=ang)
            placed.append(r.buffer(0.25))
            return t, round(size, 2), (round(x, 2), round(y, 2)), [round(v, 1) for v in r.bounds]
        size = round(size - 0.05, 2)
    return None


report = []


def put(s, regions, anchor, smax, **kw):
    alts = s if isinstance(s, (list, tuple)) else [s]
    for a in alts:
        r = fit(a, regions, anchor, smax, **kw)
        if r:
            report.append((a, r[1], r[2], r[3]))
            return r
    report.append((alts[0], "NOT PLACED"))
    return None


def under(r, gap=0.45):
    """anchor for the next line: below the one just placed"""
    return (r[2][0], r[3][3] + gap + 0.5) if r else (0, 0)


# title block, right of the volume-up key (owner's wording)
TOP = [(20.6, 0.8, 41.0, 9.6)]
r = put("PARAKHNEVICH_DESIGN", TOP, (30.8, 1.6), 1.5)
r = put("POWERED BY: XMOS XU316", TOP, under(r), 1.0)
r = put(["CS43131 / TLV320ADC3120 / REV" + REV, "CS43131 / REV" + REV], TOP, under(r), 0.9)
MID = [(28.3, 9.6, 41.0, 20.0)]
r = put("PROJECT_MICRODAC", MID, (34.6, 12.0), 1.2)
r = put("DEVKIT_REV" + REV, MID, under(r), r[1] if r else 1.0)
# keys: outside the cross, next to their own key
put("ГРОМЧЕ", [(6.6, 5.6, 11.2, 10.0), (11.0, 0.6, 20.5, 3.2)], (9.0, 8.6), 1.1)
put("ТИШЕ", [(11.0, 25.9, 20.5, 29.0)], (15.7, 26.9), 1.1)
put("НАЗАД", [(1.0, 19.1, 11.0, 23.0)], (7.2, 19.9), 1.1)
put("ВПЕРЁД", [(20.4, 19.1, 28.3, 23.0)], (24.2, 19.9), 1.1)
# display / driver
put("./V1SUAL1S3D_SP3CTRUM", [(41.1, 6.0, 44.3, 44.0)], (42.7, 25.0), 1.3, angles=(90,))
DRV = [(43.6, 43.6, 63.4, 58.6), (35.5, 40.6, 44.3, 47.0)]
if not put("ТУТ ДРАЙВЕР ВИЗУАЛИЗАТОРА", DRV, (53.4, 44.6), 1.0):
    report.pop()
    r = put("ТУТ ДРАЙВЕР", DRV, (53.4, 54.6), 1.0)
    put("ВИЗУАЛИЗАТОРА", DRV, under(r), 1.0)
# jack (owner's warning) + pin-out
JK = [(0.8, 23.2, 17.0, 44.4)]
r = put("./PLUG_1N_3AR2_H3RE", JK, (8.0, 28.6), 1.1)
r = put("NO_LARGE_LOAD_EARS", JK, under(r), 1.0)
r = put("IT_WILL_BLOW_UP", JK, under(r), 1.0)
put("CTIA: L / R / GND / MIC", JK, (7.0, 42.5), 0.9)
# ports first (least room), then the brain
CH = [(12.5, 57.4, 21.2, 78.2), (12.5, 81.0, 24.6, 88.8)]
r = put("./CHARGE_PORT", CH, (13.4, 78.0), 1.0, angles=(0, 270))
put(["ЗАРЯДКА ТУТ ->", "ЗАРЯДКА ТУТ"], CH, (15.0, 78.0), 1.0, angles=(270, 0))
# the phone port's label beside J1 on the side away from J4, so it can't be read as the charger's
put("./1NT3RFAC3", [(23.6, 84.4, 42.6, 88.8), (37.6, 84.4, 42.1, 94.6)], (39.8, 90.5), 1.0, angles=(0, 270), smin=0.75)
put("./DBU6", [(42.4, 93.0, 57.0, 94.6), (43.0, 84.4, 56.5, 86.6)], (49.0, 93.8), 1.0)
# the brain: whichever side of U9 has room, arrow pointing at it
best = None
for s_, reg, anc in (("ТУТ МОЗГ ->", [(12.5, 57.4, 25.0, 79.0)], (21.0, 70.0)),
                     ("ТУТ МОЗГ v", [(24.0, 59.8, 37.0, 65.3)], (30.5, 64.4)),
                     ("<- ТУТ МОЗГ", [(34.8, 66.0, 44.5, 80.0)], (39.0, 73.0)),
                     ("^ ТУТ МОЗГ ^", [(25.0, 77.3, 36.0, 81.0)], (30.5, 78.2))):
    r = fit(s_, reg, anc, 1.1)
    if r:
        if best is None or r[1] > best[1]:
            if best:
                b.Delete(best[0]); placed.remove(best[4])
            best = r + (placed[-1],)
        else:
            b.Delete(r[0]); placed.pop()
report.append((best[0].GetText(), best[1], best[2], best[3]) if best else ("ТУТ МОЗГ", "NOT PLACED"))

# stitching vias under a label go
lab = unary_union(placed)
n0 = 0
for t in stitch:
    if lab.intersects(Point(xy(t.GetPosition())).buffer(L(t.GetWidth()) / 2 - 0.15)):
        b.Delete(t); n0 += 1
print("stitching vias under labels removed:", n0)
for k in report:
    print(k)
bd.save()
