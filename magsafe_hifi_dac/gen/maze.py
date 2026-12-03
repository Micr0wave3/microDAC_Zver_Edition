"""Small grid router for the last few connections the autorouter leaves open.

python3 maze.py NET REF1 PAD1 REF2 PAD2 [width]
python3 maze.py NET @ x,y REF2 PAD2 [width]     (start at a via / track end at board mm x,y)
Routes on F.Cu / B.Cu (inner layers are planes), with through vias, honouring netclass clearances
of the other copper on the board. Adds the result as locked tracks."""
import sys, heapq, math
import pcbnew
from shapely.geometry import Point, LineString, Polygon, box
from shapely.ops import unary_union
from shapely.prepared import prep
from pcblib import OX, OY, BW, BH, L, P, mm, rounded_rect_poly

import os
PCB = os.environ.get("MAZE_PCB", "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb")
netname, r1, p1, r2, p2 = sys.argv[1:6]
W = float(sys.argv[6]) if len(sys.argv) > 6 else 0.15
CLR = float(os.environ.get("MAZE_CLR", "0.15"))   # a little above the 0.127 rule
VIA_D, VIA_DR = 0.5, 0.25
STEP = 0.05
import os
VIA_COST = float(os.environ.get("VIA_COST", "1.2"))

b = pcbnew.LoadBoard(PCB)
fps = {f.GetReference(): f for f in b.GetFootprints()}
def padobj(ref, num):
    for pd in fps[ref].Pads():
        if pd.GetNumber() == num:
            return pd
    raise KeyError(ref + num)
if r2 == "@":
    Bp = None
    bpt = tuple(float(v) for v in p2.split(","))
else:
    Bp = padobj(r2, p2)
    bpt = L(Bp.GetPosition())
if r1 == "@":
    A = None
    a = tuple(float(v) for v in p1.split(","))
else:
    A = padobj(r1, p1)
    a = L(A.GetPosition())

LAYERS = {0: pcbnew.F_Cu, 1: pcbnew.B_Cu}

def pad_shape(pd, layer):
    if not pd.IsOnLayer(layer):
        return None
    sh = pd.GetEffectivePolygon()
    pts = []
    for i in range(sh.OutlineCount()):
        o = sh.Outline(i)
        pts = [(pcbnew.ToMM(o.CPoint(k).x) - OX, pcbnew.ToMM(o.CPoint(k).y) - OY) for k in range(o.PointCount())]
    return Polygon(pts) if len(pts) >= 3 else Point(L(pd.GetPosition())).buffer(0.3)

obs = {0: [], 1: []}
for fp in b.GetFootprints():
    for pd in fp.Pads():
        if pd.GetDrillSize().x > 0:
            # drilled holes (plated or not) keep 0.3 mm from any copper of another net
            hole = Point(L(pd.GetPosition())).buffer(pcbnew.ToMM(pd.GetDrillSize().x) / 2 + 0.3 - CLR)
            if pd.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH or pd.GetNetname() != netname:
                obs[0].append(hole); obs[1].append(hole)
        same = pd.GetNetname() == netname
        for li, lay in LAYERS.items():
            s = pad_shape(pd, lay)
            if s is not None and not same:
                obs[li].append(s)
for t in b.GetTracks():
    if t.GetNetname() == netname:
        continue
    if t.GetClass() == "PCB_VIA":
        c = Point(L(t.GetPosition())).buffer(pcbnew.ToMM(t.GetWidth()) / 2)
        obs[0].append(c); obs[1].append(c)
    else:
        li = 0 if t.GetLayer() == pcbnew.F_Cu else 1 if t.GetLayer() == pcbnew.B_Cu else None
        if li is not None:
            obs[li].append(LineString([L(t.GetStart()), L(t.GetEnd())]).buffer(pcbnew.ToMM(t.GetWidth()) / 2))
for z in b.Zones():
    if z.GetIsRuleArea() and z.GetDoNotAllowTracks():
        ol = z.Outline().Outline(0)
        poly = Polygon([(pcbnew.ToMM(ol.CPoint(k).x) - OX, pcbnew.ToMM(ol.CPoint(k).y) - OY) for k in range(ol.PointCount())])
        for li, lay in LAYERS.items():
            if z.IsOnLayer(lay):
                obs[li].append(poly)
board_in = Polygon(rounded_rect_poly(0.0)).buffer(-0.3)

track_block = {li: prep(unary_union(obs[li]).buffer(CLR + W / 2)) for li in obs}
via_block = prep(unary_union(obs[0] + obs[1]).buffer(CLR + VIA_D / 2))
edge_tr = prep(board_in.buffer(-W / 2))
edge_via = prep(board_in.buffer(-VIA_D / 2))

# grid aligned to the first pad centre (fine-pitch end)
x0 = a[0] - STEP * math.ceil((a[0] - min(a[0], bpt[0]) + 5) / STEP); x1 = max(a[0], bpt[0]) + 5
y0 = a[1] - STEP * math.ceil((a[1] - min(a[1], bpt[1]) + 5) / STEP); y1 = max(a[1], bpt[1]) + 5
nx, ny = int((x1 - x0) / STEP) + 1, int((y1 - y0) / STEP) + 1
def xy(i, j):
    return (x0 + i * STEP, y0 + j * STEP)
def cell(pt):
    return (int(round((pt[0] - x0) / STEP)), int(round((pt[1] - y0) / STEP)))

# The start/end pads themselves are free on F.Cu (their own copper)
padA = pad_shape(A, pcbnew.F_Cu) if A is not None else Point(a).buffer(0.25)
padB = pad_shape(Bp, pcbnew.F_Cu) if Bp is not None else Point(bpt).buffer(0.25)
free_geom = unary_union([padA, padB]).buffer(W / 2)
free_pads = prep(free_geom)
# MAZE_NOF="x0,y0,x1,y1;..." : boxes where F.Cu may not be used (vias still allowed), to keep a
# long run on the back layer; the start point stays usable
NOF = [box(*map(float, r.split(","))) for r in os.environ.get("MAZE_NOF", "").split(";") if r]
nof = prep(unary_union(NOF).difference(Point(a).buffer(0.3))) if NOF else None
cache = {}
def ok(i, j, li):
    k = (i, j, li)
    if k not in cache:
        p = Point(xy(i, j))
        cache[k] = free_pads.contains(p) if li == 0 and free_pads.contains(p) else \
            (edge_tr.contains(p) and not track_block[li].contains(p) and not (li == 0 and nof is not None and nof.contains(p)))
    return cache[k]
# same-net vias are not copper obstacles, but their drill holes still need hole-to-hole spacing
own_vias = [L(t.GetPosition()) for t in b.GetTracks() if t.GetNetname() == netname and t.GetClass() == "PCB_VIA"]
vcache = {}
def via_ok(i, j):
    k = (i, j)
    if k not in vcache:
        p = Point(xy(i, j))
        vcache[k] = edge_via.contains(p) and not via_block.contains(p) and \
            all(math.dist(xy(i, j), q) >= VIA_DR + 0.3 for q in own_vias)
    return vcache[k]

si, sj = cell(a); ti, tj = cell(bpt)
# MAZE_LAYERS="s,g": start / goal layer (0 F.Cu, 1 B.Cu), e.g. "1,1" between two existing vias
SL, GL = (int(v) for v in os.environ.get("MAZE_LAYERS", "0,0").split(","))
start, goal = (si, sj, SL), (ti, tj, GL)
moves = [(1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (1, -1), (-1, 1), (-1, -1)]
def h(n):
    return math.hypot(n[0] - ti, n[1] - tj) * STEP
openq = [(h(start), 0.0, start, None)]
came, gbest = {}, {start: 0.0}
while openq:
    f, g, n, parent = heapq.heappop(openq)
    if n in came:
        continue
    came[n] = parent
    if n == goal:
        break
    i, j, li = n
    for di, dj in moves:
        m = (i + di, j + dj, li)
        if not (0 <= m[0] < nx and 0 <= m[1] < ny) or not ok(*m):
            continue
        ng = g + math.hypot(di, dj) * STEP * (1.0 if li == 0 else 1.15)
        if ng < gbest.get(m, 1e9):
            gbest[m] = ng; heapq.heappush(openq, (ng + h(m), ng, m, n))
    m = (i, j, 1 - li)
    if via_ok(i, j) and ok(*m):
        ng = g + VIA_COST
        if ng < gbest.get(m, 1e9):
            gbest[m] = ng; heapq.heappush(openq, (ng + h(m), ng, m, n))
if goal not in came:
    print("NO PATH for", netname); sys.exit(1)
path = []
n = goal
while n is not None:
    path.append(n); n = came[n]
path.reverse()

# compress into straight runs per layer
net = b.FindNet(netname)
segs, vias = [], []
run = [path[0]]
def flush(run):
    pts = [run[0]]
    for k in range(1, len(run) - 1):
        d1 = (run[k][0] - pts[-1][0], run[k][1] - pts[-1][1])
        d2 = (run[k + 1][0] - run[k][0], run[k + 1][1] - run[k][1])
        if d1[0] * d2[1] - d1[1] * d2[0] != 0:
            pts.append(run[k])
    pts.append(run[-1])
    li = run[0][2]
    P_ = [xy(p[0], p[1]) for p in pts]
    # string pulling: jump to the farthest corner that is in clear line of sight
    def clear(u, v):
        ln = LineString([u, v])
        if li == 0:
            ln = ln.difference(free_geom)
            if ln.is_empty:
                return True
        return edge_tr.contains(ln) and not track_block[li].intersects(ln)
    out = [P_[0]]; k = 0
    while k < len(P_) - 1:
        j = len(P_) - 1
        while j > k + 1 and not clear(P_[k], P_[j]):
            j -= 1
        out.append(P_[j]); k = j
    for u, v in zip(out, out[1:]):
        segs.append((li, u, v))
for k in range(1, len(path)):
    if path[k][2] != path[k - 1][2]:
        if len(run) > 1:
            flush(run)
        vias.append(xy(path[k][0], path[k][1]))
        run = [path[k]]
    else:
        run.append(path[k])
if len(run) > 1:
    flush(run)
# snap the ends onto the pad centres
segs[0] = (segs[0][0], a, segs[0][2]); segs[-1] = (segs[-1][0], segs[-1][1], bpt)
length = 0.0
for li, u, v in segs:
    t = pcbnew.PCB_TRACK(b); t.SetStart(P(*u)); t.SetEnd(P(*v)); t.SetLayer(LAYERS[li]); t.SetWidth(mm(W))
    t.SetNet(net); t.SetLocked(True); b.Add(t); length += math.dist(u, v)
for v in vias:
    vv = pcbnew.PCB_VIA(b); vv.SetPosition(P(*v)); vv.SetViaType(pcbnew.VIATYPE_THROUGH)
    vv.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); vv.SetWidth(mm(VIA_D)); vv.SetDrill(mm(VIA_DR)); vv.SetNet(net)
    vv.SetLocked(True); b.Add(vv)
pcbnew.SaveBoard(PCB, b)
print("routed", netname, "segments", len(segs), "vias", len(vias), "length %.1f mm" % length)
