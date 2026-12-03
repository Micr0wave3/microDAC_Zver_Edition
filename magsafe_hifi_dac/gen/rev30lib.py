"""Helpers for the rev 3.0 board edit: net names, tracks / vias, footprint swaps, rip-up to the next
junction, drag-moves, courtyard collision checks."""
import uuid
import pcbnew
from shapely.geometry import Point, LineString, Polygon, MultiPoint, box
from shapely.ops import unary_union
from pcblib import OX, OY, P, mm, zone
from design2 import BY_REF, PROJECT

OUT = "/home/claude/" + PROJECT
PCB = OUT + "/" + PROJECT + ".kicad_pcb"
PRJLIB = OUT + "/" + PROJECT + ".pretty"
FPLIB = "/usr/share/kicad/footprints/"
F, B, IN1, IN2 = pcbnew.F_Cu, pcbnew.B_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu
L = pcbnew.ToMM
_ns = uuid.UUID("6f1e3c2a-1d0b-4c55-9a77-2b6d3f0e9c11")


def U(key):
    return str(uuid.uuid5(_ns, "v2-" + key))


def kname(n):
    return n if (n == "GND" or n.startswith("/") or n.startswith("unconnected-")) else "/" + n


class Board:
    def __init__(self, path=PCB):
        self.path = path
        self.b = pcbnew.LoadBoard(path)

    def save(self, path=None):
        pcbnew.SaveBoard(path or self.path, self.b)

    # ---------------------------------------------------------------- basics
    def net(self, name):
        n = self.b.FindNet(kname(name))
        if n is None:
            n = pcbnew.NETINFO_ITEM(self.b, kname(name))
            self.b.Add(n)
        return n

    @staticmethod
    def pt(v):
        return (round(L(v.x) - OX, 4), round(L(v.y) - OY, 4))

    def fp(self, ref):
        for f in self.b.GetFootprints():
            if f.GetReference() == ref:
                return f
        raise KeyError(ref)

    def pad(self, ref, num):
        for p in self.fp(ref).Pads():
            if p.GetNumber() == num:
                return p
        raise KeyError(ref + "." + num)

    def padxy(self, ref, num):
        return self.pt(self.pad(ref, num).GetPosition())

    def pads(self, ref, num):
        return [self.pt(p.GetPosition()) for p in self.fp(ref).Pads() if p.GetNumber() == num]

    def T(self, n, layer, pts, w=0.15, locked=True):
        out = []
        for a, c in zip(pts, pts[1:]):
            if abs(a[0] - c[0]) < 1e-6 and abs(a[1] - c[1]) < 1e-6:
                continue
            t = pcbnew.PCB_TRACK(self.b)
            t.SetStart(P(*a)); t.SetEnd(P(*c)); t.SetLayer(layer); t.SetWidth(mm(w)); t.SetNet(self.net(n))
            t.SetLocked(locked)
            self.b.Add(t)
            out.append(t)
        return out

    def V(self, n, at, d=0.45, drill=0.2, locked=True):
        v = pcbnew.PCB_VIA(self.b)
        v.SetPosition(P(*at)); v.SetViaType(pcbnew.VIATYPE_THROUGH); v.SetLayerPair(F, B)
        v.SetWidth(mm(d)); v.SetDrill(mm(drill)); v.SetNet(self.net(n)); v.SetLocked(locked)
        self.b.Add(v)
        return v

    # ---------------------------------------------------------------- footprints
    def new_fp(self, ref, x, y, rot, keep_path=None):
        """footprint for design2 part `ref` from its library, nets from design2 (None pins get
        KiCad's unconnected-(REF-PIN-PadN) names later from sync), placed at x, y, rot."""
        p = BY_REF[ref]
        lib, name = p["fp"].split(":")
        path = PRJLIB if lib == PROJECT else FPLIB + lib + ".pretty"
        f = pcbnew.FootprintLoad(path, name)
        assert f is not None, p["fp"]
        f.SetFPID(pcbnew.LIB_ID(lib, name))
        f.SetReference(ref); f.SetValue(p["value"])
        f.SetPath(keep_path if keep_path is not None else pcbnew.KIID_PATH("/" + U("sym" + ref)))
        f.SetProperty("Sheetfile", PROJECT + ".kicad_sch"); f.SetProperty("Sheetname", "")
        if p.get("mpn"):
            f.SetProperty("MPN", p["mpn"])
        if p.get("desc"):
            f.SetProperty("Description", p["desc"])
        f.Reference().SetLayer(pcbnew.F_Fab)
        f.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.5), mm(0.5)))
        f.Reference().SetTextThickness(mm(0.07))
        f.Value().SetVisible(False)
        for pad in f.Pads():
            n = p["nets"].get(pad.GetNumber())
            if n:
                pad.SetNet(self.net(n))
        self.b.Add(f)
        f.SetPosition(P(x, y)); f.SetOrientationDegrees(rot)
        return f

    def swap_fp(self, ref, x=None, y=None, rot=None):
        old = self.fp(ref)
        ox, oy = self.pt(old.GetPosition())
        orot = old.GetOrientationDegrees()
        path = pcbnew.KIID_PATH(old.GetPath().AsString())
        self.b.Delete(old)
        return self.new_fp(ref, ox if x is None else x, oy if y is None else y, orot if rot is None else rot,
                           keep_path=path)

    # ---------------------------------------------------------------- copper graph
    def _copper(self):
        segs, vias = [], []
        for t in self.b.GetTracks():
            (vias if t.GetClass() == "PCB_VIA" else segs).append(t)
        return segs, vias

    def delete_net_copper(self, netnames, keep=lambda t: False):
        n = 0
        for t in list(self.b.GetTracks()):
            if t.GetNetname() in [kname(x) for x in netnames] and not keep(t):
                self.b.Delete(t); n += 1
        return n

    def rip_from_pads(self, refs, stop_refs=None, verbose=False):
        """delete copper leaving the pads of `refs` up to the next junction: a point with another
        footprint's pad, a branch (3+ ends), a zone-connected via with other copper, or a dead end.
        GND copper stops at the first via (the via goes too)."""
        refs = set(refs)
        segs, vias = self._copper()
        tol = 0.02

        def close(a, c):
            return abs(a[0] - c[0]) < tol and abs(a[1] - c[1]) < tol

        pad_shapes = []                          # (ref, layerset, polygon, net)
        for f in self.b.GetFootprints():
            for p in f.Pads():
                sp_ = p.GetEffectivePolygon(); o = sp_.Outline(0)
                poly = Polygon([(L(o.CPoint(k).x) - OX, L(o.CPoint(k).y) - OY) for k in range(o.PointCount())])
                lay = [l for l in (F, B) if p.IsOnLayer(l)]
                pad_shapes.append((f.GetReference(), lay, poly.buffer(0.01), p.GetNetname()))
        alive = {t.m_Uuid.AsString(): t for t in segs + vias}
        dead = set()

        def ends_at(pt_, layer, net):
            out = []
            for t in segs:
                u = t.m_Uuid.AsString()
                if u in dead or t.GetNetname() != net or t.GetLayer() != layer:
                    continue
                s, e = self.pt(t.GetStart()), self.pt(t.GetEnd())
                if close(s, pt_):
                    out.append((t, e))
                elif close(e, pt_):
                    out.append((t, s))
            return out

        def via_at(pt_, net):
            for v in vias:
                if v.m_Uuid.AsString() not in dead and v.GetNetname() == net and close(self.pt(v.GetPosition()), pt_):
                    return v
            return None

        def pad_at(pt_, layer, net):
            q = Point(pt_)
            return [r for r, lay, poly, n in pad_shapes if n == net and layer in lay and poly.contains(q)]

        removed = 0
        for f in self.b.GetFootprints():
            if f.GetReference() not in refs:
                continue
            for p in f.Pads():
                net = p.GetNetname()
                if not net:
                    continue
                sp_ = p.GetEffectivePolygon(); o = sp_.Outline(0)
                poly = Polygon([(L(o.CPoint(k).x) - OX, L(o.CPoint(k).y) - OY) for k in range(o.PointCount())]).buffer(0.02)
                for layer in (F, B):
                    if not p.IsOnLayer(layer):
                        continue
                    starts = []
                    for t in segs:
                        if t.GetNetname() != net or t.GetLayer() != layer or t.m_Uuid.AsString() in dead:
                            continue
                        s, e = self.pt(t.GetStart()), self.pt(t.GetEnd())
                        if poly.contains(Point(s)):
                            starts.append((t, e))
                        elif poly.contains(Point(e)):
                            starts.append((t, s))
                    for t, nxt in starts:
                        cur_t, cur_l, cur = t, layer, nxt
                        while True:
                            if cur_t.m_Uuid.AsString() in dead:
                                break
                            dead.add(cur_t.m_Uuid.AsString()); removed += 1
                            others = pad_at(cur, cur_l, net)
                            if any(r not in refs for r in others):
                                break
                            if others:              # another pad of a ripped part: stop here
                                break
                            v = via_at(cur, net)
                            cont = ends_at(cur, cur_l, net)
                            if v is not None:
                                other = [(tt, e) for l2 in (F, B) for tt, e in ends_at(cur, l2, net)]
                                if net == "GND" and not other:
                                    dead.add(v.m_Uuid.AsString()); break
                                if len(other) == 1:
                                    dead.add(v.m_Uuid.AsString())
                                    cur_t, nx = other[0]
                                    cur_l = cur_t.GetLayer(); cur = nx
                                    continue
                                if not other:
                                    dead.add(v.m_Uuid.AsString())
                                break
                            if len(cont) == 1:
                                cur_t, cur = cont[0]
                                continue
                            break
        for u in dead:
            if u in alive:
                self.b.Delete(alive[u])
        if verbose:
            print("ripped", len(dead), "items from", sorted(refs))
        return len(dead)

    def drag(self, ref, dx, dy):
        """move a footprint and the track ends sitting on its pads (a KiCad drag)."""
        f = self.fp(ref)
        polys = []
        for p in f.Pads():
            sp_ = p.GetEffectivePolygon(); o = sp_.Outline(0)
            polys.append((p.GetNetname(), Polygon([(L(o.CPoint(k).x) - OX, L(o.CPoint(k).y) - OY)
                                                   for k in range(o.PointCount())]).buffer(0.02)))
        x, y = self.pt(f.GetPosition())
        f.SetPosition(P(x + dx, y + dy))
        n = 0
        for t in self.b.GetTracks():
            if t.GetClass() == "PCB_VIA":
                continue
            for get, put in ((t.GetStart, t.SetStart), (t.GetEnd, t.SetEnd)):
                q = self.pt(get())
                if any(net == t.GetNetname() and poly.contains(Point(q)) for net, poly in polys):
                    put(P(q[0] + dx, q[1] + dy)); n += 1
        return n

    # ---------------------------------------------------------------- checks
    def courtyard(self, f):
        cy = f.GetCourtyard(pcbnew.F_CrtYd)
        if cy.OutlineCount():
            o = cy.Outline(0)
            return Polygon([(L(o.CPoint(k).x) - OX, L(o.CPoint(k).y) - OY) for k in range(o.PointCount())])
        bb = f.GetBoundingBox(False, False)
        return box(L(bb.GetX()) - OX, L(bb.GetY()) - OY, L(bb.GetRight()) - OX, L(bb.GetBottom()) - OY)

    def overlaps(self, refs=None, ignore=("Art",)):
        fps = [f for f in self.b.GetFootprints() if not f.GetReference().startswith(ignore) and not f.IsFlipped()]
        cys = [(f.GetReference(), self.courtyard(f)) for f in fps]
        out = []
        for i in range(len(cys)):
            for j in range(i + 1, len(cys)):
                (ra, a), (rb, c) = cys[i], cys[j]
                if refs and ra not in refs and rb not in refs:
                    continue
                if a.intersects(c) and a.intersection(c).area > 1e-4:
                    out.append((ra, rb, round(a.intersection(c).area, 3)))
        return out


def clean_stitching(bd, refs=None, margin=0.25, verbose=True):
    """remove GND vias with no track on them (stitching vias) that sit in a courtyard or too close to
    copper of another net (they block the router and break clearances after the moves)."""
    b = bd.b
    cys = [bd.courtyard(f).buffer(0.15) for f in b.GetFootprints()
           if not f.GetReference().startswith(("Art", "H")) and (refs is None or f.GetReference() in refs)]
    cy_u = unary_union(cys)
    other = []
    for t in b.GetTracks():
        if t.GetNetname() == "GND":
            continue
        if t.GetClass() == "PCB_VIA":
            other.append(Point(bd.pt(t.GetPosition())).buffer(L(t.GetWidth()) / 2))
        else:
            other.append(LineString([bd.pt(t.GetStart()), bd.pt(t.GetEnd())]).buffer(L(t.GetWidth()) / 2))
    for f in b.GetFootprints():
        for p in f.Pads():
            if p.GetNetname() != "GND":
                sp_ = p.GetEffectivePolygon(); o = sp_.Outline(0)
                other.append(Polygon([(L(o.CPoint(k).x) - OX, L(o.CPoint(k).y) - OY) for k in range(o.PointCount())]))
    oth = unary_union(other)
    ends = set()
    for t in b.GetTracks():
        if t.GetNetname() == "GND" and t.GetClass() != "PCB_VIA":
            for q in (bd.pt(t.GetStart()), bd.pt(t.GetEnd())):
                ends.add((round(q[0], 2), round(q[1], 2)))
    gone = []
    for t in list(b.GetTracks()):
        if t.GetClass() != "PCB_VIA" or t.GetNetname() != "GND":
            continue
        q = bd.pt(t.GetPosition())
        if (round(q[0], 2), round(q[1], 2)) in ends:
            continue
        c = Point(q).buffer(L(t.GetWidth()) / 2)
        if cy_u.intersects(c) or oth.distance(c) < margin:
            gone.append(t)
    for t in gone:
        b.Delete(t)
    if verbose:
        print("stitching vias removed:", len(gone))
    return len(gone)
