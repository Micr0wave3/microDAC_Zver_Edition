"""Rev 3.1 helpers shared by the routing-repair steps."""
import pcbnew
L = pcbnew.ToMM
PLANE_NETS = {"/VBUS_PHONE", "/VBUS_CHG", "/+0V9", "/LED_5V", "GND"}


def key(p):
    return (round(L(p.x), 3), round(L(p.y), 3))


def prune(b):
    """remove dangling tracks and orphan signal vias until nothing changes"""
    total = 0
    while True:
        pads = []
        for f in b.GetFootprints():
            for p in f.Pads():
                pads.append((p, p.GetNetname()))
        tracks = [t for t in b.GetTracks() if t.GetClass() != "PCB_VIA"]
        vias = [t for t in b.GetTracks() if t.GetClass() == "PCB_VIA"]
        ends = {}
        for t in tracks:
            for q in (t.GetStart(), t.GetEnd()):
                ends.setdefault((t.GetNetname(), t.GetLayer(), key(q)), []).append(t)
        via_at = {(v.GetNetname(), key(v.GetPosition())): v for v in vias}

        def on_pad(net, layer, q):
            for p, n in pads:
                if n == net and p.IsOnLayer(layer) and p.HitTest(q, 60000):
                    return True
            return False

        def touches_track_mid(t, q):
            for o in tracks:
                if o is t or o.GetNetname() != t.GetNetname() or o.GetLayer() != t.GetLayer():
                    continue
                if o.HitTest(q, 1000) and key(o.GetStart()) != key(q) and key(o.GetEnd()) != key(q):
                    return True
            return False

        kill = []
        for t in tracks:
            for q in (t.GetStart(), t.GetEnd()):
                n, lay = t.GetNetname(), t.GetLayer()
                if len(ends.get((n, lay, key(q)), [])) > 1:
                    continue
                if (n, key(q)) in via_at or any(v.GetNetname() == n and (v.GetPosition() - q).EuclideanNorm() < 30000
                                                 for v in vias):
                    continue
                if on_pad(n, lay, q) or touches_track_mid(t, q):
                    continue
                kill.append(t)
                break
        for v in vias:
            n = v.GetNetname()
            if n in PLANE_NETS:
                continue
            c = sum(1 for t in tracks if t.GetNetname() == n and t.HitTest(v.GetPosition(), 1000))
            if c <= 1 and not on_pad(n, pcbnew.F_Cu, v.GetPosition()) and not on_pad(n, pcbnew.B_Cu, v.GetPosition()):
                kill.append(v)
        if not kill:
            return total
        for t in set(kill):
            b.Delete(t)
        total += len(set(kill))




PROTECT = {"/HP_L", "/HP_R", "/USB_DP", "/USB_DM"}
PRO = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pro"


def clash_rip(b, protect=PROTECT, rounds=8, tag="/tmp/r31_clash"):
    """delete one item of every copper clash KiCad's DRC finds (never a pad, the display matrix or
    a protected line; a lone ground via first, else the shorter track), prune, repeat"""
    import re, shutil
    PROTECT_ = protect
    OUT_ = None
    for it in range(rounds):
        shutil.copy(PRO, tag + ".kicad_pro")       # before saving: KiCad keeps the project it saw first
        pcbnew.SaveBoard(tag + ".kicad_pcb", b)
        shutil.copy(PRO, tag + ".kicad_pro")
        db = pcbnew.LoadBoard(tag + ".kicad_pcb")
        pcbnew.ZONE_FILLER(db).Fill(db.Zones())
        pcbnew.WriteDRCReport(db, tag + ".rpt", pcbnew.EDA_UNITS_MILLIMETRES, False)
        txt = open(tag + ".rpt").read()
        blocks = re.findall(r"^\[(clearance|hole_clearance|solder_mask_bridge|shorting_items|tracks_crossing)\]:.*\n((?:    .*\n)+)",
                            txt, re.M)
        # one item of each clashing pair goes: never a pad, never the display matrix or the critical lines,
        # a ground stitching via before anything else, otherwise the shorter of two tracks
        items = {}
        for t in b.GetTracks():
            kind = "Via" if t.GetClass() == "PCB_VIA" else "Track"
            p = t.GetPosition() if kind == "Via" else t.GetStart()
            items.setdefault((kind, t.GetNetname(), round(L(p.x), 3), round(L(p.y), 3)), []).append(t)
        tracked = set()
        for t in b.GetTracks():
            if t.GetClass() != "PCB_VIA":
                tracked.add((t.GetNetname(), round(L(t.GetStart().x), 3), round(L(t.GetStart().y), 3)))
                tracked.add((t.GetNetname(), round(L(t.GetEnd().x), 3), round(L(t.GetEnd().y), 3)))

        def rank(kind, net, x, y, objs):
            if net.startswith("/SPEC_") or net in PROTECT_:
                return 9
            if kind == "Via" and net == "GND" and (net, x, y) not in tracked:
                return 0
            if kind == "Via":
                return 2
            return 1 + min(L(o.GetLength()) for o in objs) / 100.0
        targets = set()
        for kind, body in blocks:
            cands = []
            for x, y, what in re.findall(r"@\(([\d.]+) mm, ([\d.]+) mm\): (.*)", body):
                if what.startswith("Track") or what.startswith("Via"):
                    net = re.search(r"\[([^\]]*)\]", what).group(1)
                    k = (what.split()[0], net, round(float(x), 3), round(float(y), 3))
                    if k in items:
                        cands.append((rank(*k, items[k]), k))
            if cands:
                cands.sort()
                if cands[0][0] < 9:
                    targets.add(cands[0][1])
                else:
                    print("  protected clash:", [c[1] for c in cands])
        if not targets:
            break
        n = 0
        for k in targets:
            for t in items[k]:
                b.Delete(t); n += 1
        pr = prune(b)
        print("round", it, "clash items", len(targets), "deleted", n, "pruned", pr)
