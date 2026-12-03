"""Rev 3.1: bring back rev 3.0 copper of the given nets wherever it still fits.

Every rev 3.0 track and via of the nets is put back unless it would come within the clearance of
other-net copper on the new board (pads, tracks, vias); then dangling pieces are pruned. The gaps
left (round parts that moved) are short and are filled by the maze router afterwards.
python3 rev31_restore.py SRC DST net1,net2,..."""
import sys, shutil
import pcbnew
from shapely.geometry import Point, LineString, Polygon
from shapely.strtree import STRtree
from rev30lib import Board
from rev31lib import prune

SRC, DST, NETS = sys.argv[1], sys.argv[2], set(sys.argv[3].split(","))
R30 = "/tmp/r30_final.kicad_pcb"
CLR = 0.16
L = pcbnew.ToMM
bd = Board(SRC)
b = bd.b


def xy(v):
    return (L(v.x) - 100, L(v.y) - 50)


# other-net copper per layer on the new board
obs = {pcbnew.F_Cu: [], pcbnew.B_Cu: []}
for f in b.GetFootprints():
    for p in f.Pads():
        o = p.GetEffectivePolygon().Outline(0)
        pg = Polygon([xy(o.CPoint(k)) for k in range(o.PointCount())])
        for lay in obs:
            if p.IsOnLayer(lay):
                obs[lay].append((pg, p.GetNetname()))
        if p.GetDrillSize().x > 0:          # holes: keep clear on both layers
            for lay in obs:
                obs[lay].append((Point(xy(p.GetPosition())).buffer(L(p.GetDrillSize().x) / 2 + 0.1), p.GetNetname()))
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        g = Point(xy(t.GetPosition())).buffer(L(t.GetWidth()) / 2)
        for lay in obs:
            obs[lay].append((g, t.GetNetname()))
    else:
        obs[t.GetLayer()].append((LineString([xy(t.GetStart()), xy(t.GetEnd())]).buffer(L(t.GetWidth()) / 2),
                                  t.GetNetname()))
have = set()
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        have.add((t.GetNetname(), "v") + tuple(round(c, 2) for c in xy(t.GetPosition())))
    else:
        a, z = sorted([tuple(round(c, 2) for c in xy(t.GetStart())), tuple(round(c, 2) for c in xy(t.GetEnd()))])
        have.add((t.GetNetname(), t.GetLayer()) + a + z)
trees = {lay: STRtree([g for g, _ in v]) for lay, v in obs.items()}


def clear(geom, lay, net):
    for k in trees[lay].query(geom):
        g, n = obs[lay][k]
        if n != net and g.intersects(geom):
            return False
    return True


old = pcbnew.LoadBoard(R30)
nt = nv = 0
for t in old.GetTracks():
    net = t.GetNetname()
    if net not in NETS:
        continue
    if t.GetClass() == "PCB_VIA":
        if (net, "v") + tuple(round(c, 2) for c in xy(t.GetPosition())) in have:
            continue
        g = Point(xy(t.GetPosition())).buffer(L(t.GetWidth()) / 2 + CLR)
        if clear(g, pcbnew.F_Cu, net) and clear(g, pcbnew.B_Cu, net):
            bd.V(net, xy(t.GetPosition()), d=L(t.GetWidth()), drill=L(t.GetDrillValue()))
            nv += 1
    else:
        a, z = sorted([tuple(round(c, 2) for c in xy(t.GetStart())), tuple(round(c, 2) for c in xy(t.GetEnd()))])
        if (net, t.GetLayer()) + a + z in have:
            continue
        g = LineString([xy(t.GetStart()), xy(t.GetEnd())]).buffer(L(t.GetWidth()) / 2 + CLR)
        if clear(g, t.GetLayer(), net):
            bd.T(net, t.GetLayer(), [xy(t.GetStart()), xy(t.GetEnd())], w=L(t.GetWidth()))
            nt += 1
print("restored", nt, "tracks", nv, "vias")
bd.save(DST)
shutil.copy("/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pro", DST.replace(".kicad_pcb", ".kicad_pro"))
