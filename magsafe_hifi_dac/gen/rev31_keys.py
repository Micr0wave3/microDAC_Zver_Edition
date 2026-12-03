"""Rev 3.1: the five key lines again, laid out as in rev 3.0.

The 0603 pull-ups (R30 R28 R31 R29 R27) no longer fit the rev 3.0 row at 1.2 mm pitch, and the
first rip-up took the key lines with them, so Freerouting had wandered them across the board.
Here the pull-ups stand in one row at 1.5 mm pitch (x 34.9-40.9, y 39.4), each key line drops
straight down from its key as before and jogs 45 degrees onto its resistor; the +1V8_D row under
the resistors is redrawn; the rest of each line is rev 3.0's copper wherever it still fits.
C28 moves 0.25 mm right so the VOL- line passes it again above the XMOS.
Freerouting's I2C_SCL detour through the pull-up area goes too (routed again afterwards).
python3 rev31_keys.py SRC DST"""
import sys, shutil
import pcbnew
from shapely.geometry import Point, LineString, Polygon, box
from shapely.strtree import STRtree
from rev30lib import Board
from pcblib import P

SRC, DST = sys.argv[1], sys.argv[2]
R30 = "/tmp/r30_final.kicad_pcb"
L = pcbnew.ToMM
KEYS = {"/BTN_PREV": ("R30", 35.6, 34.9), "/BTN_VOLDN": ("R28", 36.8, 36.4), "/BTN_NEXT": ("R31", 38.0, 37.9),
        "/BTN_PLAY": ("R29", 39.2, 39.4), "/BTN_VOLUP": ("R27", 40.4, 40.9)}
ROW_Y, JOG_Y, VIA_Y = 39.4, 35.2, 37.6
bd = Board(SRC)
b = bd.b


def xy(v):
    return (L(v.x) - 100, L(v.y) - 50)


def segs(t):
    return [xy(t.GetStart()), xy(t.GetEnd())]


# 1. the key nets' copper, the +1V8_D pieces round the old pull-ups, the I2C_SCL detour
zone = box(33.3, 36.3, 42.0, 41.0)
scl_zone = box(30.5, 36.3, 42.0, 45.0)
gone = 0
for t in list(b.GetTracks()):
    n = t.GetNetname()
    pts = [xy(t.GetPosition())] if t.GetClass() == "PCB_VIA" else segs(t)
    kill = n in KEYS
    if n == "/+1V8_D" and t.GetClass() != "PCB_VIA" and (all(zone.contains(Point(p)) for p in pts)
                                                         or {tuple(round(c, 2) for c in p) for p in pts} == {(35.6, 39.91), (33.1, 41.91)}):
        kill = True
    if n == "/I2C_SCL" and not t.IsLocked() and all(scl_zone.contains(Point(p)) for p in pts):
        kill = True
    if kill:
        b.Delete(t); gone += 1
print("deleted", gone)

# 2. pull-up row, C28
for net, (ref, xo, xn) in KEYS.items():
    f = bd.fp(ref)
    f.SetPosition(P(xn, ROW_Y)); f.SetOrientationDegrees(-90)
    assert bd.padxy(ref, "1")[1] < ROW_Y
print("C28 ripped", bd.rip_from_pads(["C28"]))
bd.fp("C28").SetPosition(P(32.35, 66.6))
bd.T("/+1V8_D", pcbnew.F_Cu, [(33.1, 41.91), (34.79, 40.22), (KEYS["/BTN_VOLUP"][2], 40.22)], w=0.2)

# 3. rev 3.0 copper of the key lines where it still fits (not the old pull-up drops)
obs = {pcbnew.F_Cu: [], pcbnew.B_Cu: []}
for f in b.GetFootprints():
    for p in f.Pads():
        o = p.GetEffectivePolygon().Outline(0)
        pg = Polygon([xy(o.CPoint(k)) for k in range(o.PointCount())])
        for lay in obs:
            if p.IsOnLayer(lay):
                obs[lay].append((pg, p.GetNetname()))
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        for lay in obs:
            obs[lay].append((Point(xy(t.GetPosition())).buffer(L(t.GetWidth()) / 2), t.GetNetname()))
    else:
        obs[t.GetLayer()].append((LineString(segs(t)).buffer(L(t.GetWidth()) / 2), t.GetNetname()))
trees = {lay: STRtree([g for g, _ in v]) for lay, v in obs.items()}


def clear(g, lay, net):
    return all(not (obs[lay][k][1] != net and obs[lay][k][0].intersects(g)) for k in trees[lay].query(g))


CLR = 0.16
old = pcbnew.LoadBoard(R30)
nt = nv = skipped = 0
for t in old.GetTracks():
    n = t.GetNetname()
    if n not in KEYS:
        continue
    ref, xo, xn = KEYS[n]
    if t.GetClass() == "PCB_VIA":
        p = xy(t.GetPosition())
        if abs(p[1] - 37.9) < 0.01:
            continue                                        # old drop via: new one below
        if clear(Point(p).buffer(L(t.GetWidth()) / 2 + CLR), pcbnew.F_Cu, n) and \
                clear(Point(p).buffer(L(t.GetWidth()) / 2 + CLR), pcbnew.B_Cu, n):
            bd.V(n, p, d=L(t.GetWidth()), drill=L(t.GetDrillValue())); nv += 1
        else:
            skipped += 1
        continue
    a, z = segs(t)
    lay = t.GetLayer()
    if lay == pcbnew.F_Cu and abs(a[0] - xo) < 0.01 and abs(z[0] - xo) < 0.01 and max(a[1], z[1]) > 38.5:
        top = min(a[1], z[1])                              # the long drop from the key: stop at the jog
        if top >= JOG_Y:
            continue
        a, z = (xo, top), (xo, JOG_Y)
    elif min(a[1], z[1]) > 37.8 and max(a[1], z[1]) < 39.0 and lay == pcbnew.F_Cu:
        continue                                            # old via-to-pad stub
    elif lay == pcbnew.B_Cu and any(abs(p[1] - 37.9) < 0.01 for p in (a, z)):
        continue                                            # first bottom leg from the old via: new one below
    g = LineString([a, z]).buffer(L(t.GetWidth()) / 2 + CLR)
    if clear(g, lay, n):
        bd.T(n, lay, [a, z], w=L(t.GetWidth())); nt += 1
    else:
        skipped += 1
print("rev 3.0 copper back:", nt, "tracks", nv, "vias;", skipped, "pieces clash and are left for the maze router")

# 4. new drops: jog, pad, via; bottom leg to where rev 3.0's line bent first
first_bend = {}
for t in old.GetTracks():
    n = t.GetNetname()
    if n in KEYS and t.GetClass() != "PCB_VIA" and t.GetLayer() == pcbnew.B_Cu:
        a, z = segs(t)
        if abs(a[1] - 37.9) < 0.01:
            first_bend[n] = z
        elif abs(z[1] - 37.9) < 0.01:
            first_bend[n] = a
for n, (ref, xo, xn) in KEYS.items():
    w = 0.2 if n == "/BTN_PREV" else 0.15
    bd.T(n, pcbnew.F_Cu, [(xo, JOG_Y), (xn, JOG_Y + abs(xn - xo)), bd.padxy(ref, "1")], w=w)
    bd.V(n, (xn, VIA_Y))
    bd.T(n, pcbnew.B_Cu, [(xn, VIA_Y), first_bend[n]], w=0.15)
bd.save(DST)
shutil.copy("/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pro", DST.replace(".kicad_pcb", ".kicad_pro"))
