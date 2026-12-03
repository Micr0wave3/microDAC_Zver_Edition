"""Rev 3.1, step C: place the (now bigger) passives so no courtyards overlap.

Chips, connectors, keys, LEDs, inductors and crystals stay where they are; every resistor,
capacitor, ferrite and diode that overlaps something, sits under a lid boss of the case, or has a
pad within 2 mm of the board edge looks for the nearest free spot (spiral search, all four
rotations). The cost of a spot: distance moved, a little for turning, the change in distance to
the pads it connects to, and a penalty for every other-net track or via its pads would land on
(those would have to be rerouted). Parts closest to a chip pick first.
Input: /tmp/r31_b.kicad_pcb  Output: /tmp/r31_c.kicad_pcb; prints every move."""
import math, sys
import pcbnew
from shapely.geometry import Polygon, Point, LineString, box
from shapely.affinity import rotate, translate
from shapely.ops import unary_union
from shapely.prepared import prep
from shapely.strtree import STRtree
from rev30lib import Board
from pcblib import P, board_polygon

SRC = sys.argv[1] if len(sys.argv) > 1 else "/tmp/r31_b.kicad_pcb"
DST = sys.argv[2] if len(sys.argv) > 2 else "/tmp/r31_c.kicad_pcb"
EDGE_PAD = 2.0          # pads at least this far from the board edge
RMAX, STEP = 7.0, 0.1
HOLES = [(4.5, 4.5), (59.5, 4.5), (14.6, 80.4), (59.5, 90.5)]
BOSS_R = 2.5            # case lid boss (4.4 mm) + 0.3

bd = Board(SRC)
b = bd.b
L = pcbnew.ToMM
# the two chips whose pads came within 2 mm of the edge move in (tracks dragged along)
bd.drag("U15", -0.5, 0.0)
bd.drag("D7", -0.2, 0.0)          # stays under the case's LED window
outline = board_polygon()
inner = outline.buffer(-EDGE_PAD)
keepout = unary_union([Point(h).buffer(BOSS_R) for h in HOLES])


def is_movable(f):
    r = f.GetReference()
    if r.startswith(("R", "C", "FB")):
        return True
    if r.startswith("D") and len(f.Pads()) == 2:
        n = int(r[1:])
        return not (8 <= n <= 87)
    return False


def poly_of(sh):
    o = sh.Outline(0)
    return Polygon([bd.pt(o.CPoint(k)) for k in range(o.PointCount())])


def court(f):
    return bd.courtyard(f)


def pads_of(f):
    out = []
    for p in f.Pads():
        sp_ = p.GetEffectivePolygon()
        out.append((p.GetNumber(), p.GetNetname(), poly_of(sp_)))
    return out


fps = [f for f in b.GetFootprints() if not f.IsFlipped()]
movable = [f for f in fps if is_movable(f)]
fixed = [f for f in fps if not is_movable(f)]
fixed_cy = [court(f) for f in fixed]

# other-net copper (tracks, vias) for the soft penalty
cu = []
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        cu.append((Point(bd.pt(t.GetPosition())).buffer(L(t.GetWidth()) / 2 + 0.13), t.GetNetname()))
    else:
        cu.append((LineString([bd.pt(t.GetStart()), bd.pt(t.GetEnd())]).buffer(L(t.GetWidth()) / 2 + 0.13),
                   t.GetNetname()))
cu_tree = STRtree([g for g, _ in cu])

# pads by net, for the wire-length term (pads of fixed parts and of movable parts as they stand)
pads_by_net = {}
for f in fps:
    for num, net, pg in pads_of(f):
        if net and net != "GND" and not net.startswith("unconnected"):
            pads_by_net.setdefault(net, []).append((f.GetReference(), pg.centroid))


def wl(ref, pads):
    s = 0.0
    for num, net, pg in pads:
        if net in pads_by_net:
            ds = [pg.centroid.distance(c) for r, c in pads_by_net[net] if r != ref]
            if ds:
                s += min(ds)
    return s


def bad(f, cy, pads, placed):
    if any(cy.intersection(o).area > 1e-4 for o in placed):
        return True
    if not all(inner.contains(pg) for _, _, pg in pads):
        return True
    if cy.intersects(keepout):
        return True
    return False


def clash_pen(pads):
    n = 0
    for num, net, pg in pads:
        for k in cu_tree.query(pg):
            g, nn = cu[k]
            if nn != net and g.intersects(pg):
                n += 1
    return n


# which movable parts are fine as they are
state = {}
for f in movable:
    state[f.GetReference()] = (court(f), pads_of(f))
order_ok, order_bad = [], []
allcy = {f.GetReference(): court(f) for f in fps}
for f in movable:
    r = f.GetReference()
    cy, pads = state[r]
    others = [allcy[o] for o in allcy if o != r]
    if bad(f, cy, pads, others):
        order_bad.append(f)
    else:
        order_ok.append(f)
placed = list(fixed_cy) + [state[f.GetReference()][0] for f in order_ok]


def chip_dist(f):
    x, y = bd.pt(f.GetPosition())
    best = 99
    for g in fixed:
        if len(g.Pads()) > 6:
            for p in g.Pads():
                best = min(best, math.hypot(*(a - c for a, c in zip(bd.pt(p.GetPosition()), (x, y)))))
    return best


order_bad.sort(key=chip_dist)
moves = []
for f in order_bad:
    r = f.GetReference()
    x0, y0 = bd.pt(f.GetPosition())
    r0 = f.GetOrientationDegrees()
    cy0, pads0 = state[r]
    wl0 = wl(r, pads0)
    placed_prep = STRtree(placed)
    best = None
    rings = int(RMAX / STEP)
    for k in range(rings + 1):
        rad = k * STEP
        if best and rad > best[0]:
            break
        n = max(1, int(2 * math.pi * rad / STEP)) if rad else 1
        for m in range(n):
            a = 2 * math.pi * m / n
            dx, dy = rad * math.cos(a), rad * math.sin(a)
            for dr, rpen in ((0, 0.0), (180, 0.3), (90, 0.5), (270, 0.5)):
                cy = rotate(cy0, -dr, origin=(x0, y0))
                cy = translate(cy, dx, dy)
                if not inner.buffer(EDGE_PAD - 0.3).contains(cy) or cy.intersects(keepout):
                    continue
                if any(placed[i].intersection(cy).area > 1e-4 for i in placed_prep.query(cy)):
                    continue
                pads = [(num, net, translate(rotate(pg, -dr, origin=(x0, y0)), dx, dy)) for num, net, pg in pads0]
                if not all(inner.contains(pg) for _, _, pg in pads):
                    continue
                cost = rad + rpen + 0.5 * max(0.0, wl(r, pads) - wl0) + 0.6 * clash_pen(pads)
                if best is None or cost < best[0]:
                    best = (cost, dx, dy, dr, cy, pads)
    if best is None:
        print("!! no spot for", r)
        placed.append(cy0)
        continue
    cost, dx, dy, dr, cy, pads = best
    f.SetPosition(P(x0 + dx, y0 + dy))
    f.SetOrientationDegrees((r0 + dr) % 360)
    placed.append(cy)
    for num, net, pg in pads:
        if net in pads_by_net:
            pads_by_net[net] = [(rr, c) for rr, c in pads_by_net[net] if rr != r] + [(r, pg.centroid)]
    moves.append((r, round(math.hypot(dx, dy), 2), dr, round(cost, 2)))
bd.save(DST)
for m in moves:
    print(m)
print("moved", len(moves), "of", len(movable), "movable; overlaps now:", len(bd.overlaps()))
