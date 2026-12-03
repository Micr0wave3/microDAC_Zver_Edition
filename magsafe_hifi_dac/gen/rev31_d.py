"""Rev 3.1, step D: rip up the copper the bigger parts broke.

1. tracks leaving the pads of every part step C moved or turned, up to the next junction
2. then, until KiCad's DRC finds no copper clash: every track or via in a clearance, hole or
   solder-mask clash goes, and with it whatever is left dangling (a track end touching nothing, a
   signal via with one track). Ground vias stay (the planes hold them); so do the vias on the In2
   islands (VBUS_PHONE, VBUS_CHG, +0V9, LED_5V) that still carry a track.
Input: /tmp/r31_c.kicad_pcb (and r31_b for the moves)  Output: /tmp/r31_d.kicad_pcb"""
import re, shutil, math
import pcbnew
from rev30lib import Board
from pcblib import OX, OY

PRO = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pro"
OUT = "/tmp/r31_d.kicad_pcb"
PLANE_NETS = {"/VBUS_PHONE", "/VBUS_CHG", "/+0V9", "/LED_5V", "GND"}
PROTECT = {"/HP_L", "/HP_R", "/USB_DP", "/USB_DM"}
L = pcbnew.ToMM

before = {f.GetReference(): (f.GetPosition(), f.GetOrientationDegrees())
          for f in pcbnew.LoadBoard("/tmp/r31_b.kicad_pcb").GetFootprints()}
bd = Board("/tmp/r31_c.kicad_pcb")
b = bd.b
moved = [f.GetReference() for f in b.GetFootprints()
         if f.GetReference() in before and (f.GetPosition() != before[f.GetReference()][0]
                                             or f.GetOrientationDegrees() != before[f.GetReference()][1])]
moved = [r for r in moved if r not in ("U15", "D7")]          # those two were dragged with their tracks
print("ripping from", len(moved), "moved parts:", bd.rip_from_pads(moved))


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
                if n == net and p.IsOnLayer(layer) and p.HitTest(q):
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
                if (n, key(q)) in via_at:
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


print("pruned", prune(b))
for it in range(8):
    pcbnew.SaveBoard("/tmp/r31_drc.kicad_pcb", b)
    shutil.copy(PRO, "/tmp/r31_drc.kicad_pro")
    db = pcbnew.LoadBoard("/tmp/r31_drc.kicad_pcb")
    pcbnew.ZONE_FILLER(db).Fill(db.Zones())
    pcbnew.WriteDRCReport(db, "/tmp/r31_drc.rpt", pcbnew.EDA_UNITS_MILLIMETRES, False)
    txt = open("/tmp/r31_drc.rpt").read()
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
        if net.startswith("/SPEC_") or net in PROTECT:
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
pcbnew.SaveBoard(OUT, b)
shutil.copy(PRO, OUT.replace(".kicad_pcb", ".kicad_pro"))
