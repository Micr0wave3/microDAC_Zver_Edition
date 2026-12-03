"""Rev 2.4, step 1: new parts on the board, changed pad nets, old copper that no longer fits.

- J1 VBUS becomes VBUS_PHONE (renamed copper), FB1 is now fed from VSYS
- J1 CC lines now go to U14 (the old Rd resistors R1/R2 move to the charger port J4)
- J2 becomes the SJ-3524 (same pads plus the tip switch TN), U13 pin 22 becomes HP_DET
- charger port J4, U14 + sink FETs + support parts, status LED block, jack ESD
- H3 moves out of J4's way; GND stitching vias under new parts are removed"""
import os, sys, uuid
import pcbnew
from shapely.geometry import Point, box
from pcblib import OX, OY, P, mm, board_polygon
from design2 import BY_REF, PROJECT

OUT = "/home/claude/" + PROJECT
PCB = OUT + "/" + PROJECT + ".kicad_pcb"
PRJLIB = OUT + "/" + PROJECT + ".pretty"
FPLIB = "/usr/share/kicad/footprints/"
_ns = uuid.UUID("6f1e3c2a-1d0b-4c55-9a77-2b6d3f0e9c11")
def U(key):
    return str(uuid.uuid5(_ns, "v2-" + key))
def kname(n):
    return n if (n == "GND" or n.startswith("/") or n.startswith("unconnected-")) else "/" + n
L = pcbnew.ToMM

NEW = {
    # charger port (14 mm from J1 so two plug overmolds fit), Rd resistors right above its CC pins, TVS
    "J4": (18.0, 91.85, 0), "R1": (17.23, 86.0, 0), "R2": (19.27, 86.0, 180), "D4": (17.6, 84.3, 0),
    # phone-port TVS next to J1 (FB1's old spot), negative-transient Schottky + VBUS cap below the FETs
    "D3": (37.0, 85.2, 0), "D1": (47.0, 80.9, 0), "C62": (47.0, 83.2, 0),
    # charge-through controller, rotated 180: CC pins at the corner facing J1, power pins at the bottom
    "U14": (54.6, 78.6, 180),
    # sink FETs above the gate/VSYS fan-out, drains facing up (joined on top)
    "Q2": (49.6, 75.9, 90), "Q1": (45.8, 75.9, 90),
    "C63": (51.4, 81.0, 270), "C64": (52.75, 82.2, 270),
    "C67": (56.2, 82.9, 270), "C65": (57.8, 83.2, 270), "R32": (58.6, 81.2, 0), "R33": (59.6, 82.65, 270),
    "C66": (60.0, 78.8, 0), "R36": (59.0, 76.9, 90), "R35": (60.0, 76.9, 270), "C71": (61.6, 81.9, 0),
    "R34": (52.9, 75.45, 0), "D2": (56.4, 74.7, 0), "C68": (55.7, 72.45, 0), "C69": (56.4, 70.3, 0),
    "C72": (61.3, 71.95, 0), "C73": (61.3, 74.35, 0),
    # status LED block, top of the right column
    "U15": (59.9, 61.0, 90), "C75": (56.5, 58.6, 90), "C74": (56.5, 63.5, 90), "R37": (58.6, 66.0, 270),
    "R38": (59.6, 65.9, 90), "R39": (60.6, 65.9, 90), "R40": (61.6, 65.9, 90), "D7": (60.4, 69.0, 0),
    # jack detect pull-up under the DAC, ESD diodes on the HP_L / HP_R runs just outside the jack
    "R41": (18.8, 46.4, 90), "D5": (12.9, 39.7, 180), "D6": (12.99, 42.5, 180),
}
MOVE = {"H3": (14.6, 80.4, 0), "FB1": (52.4, 73.2, 180)}

loaded = {}
for ref in list(NEW) + ["J2"]:
    p = BY_REF[ref]
    lib, name = p["fp"].split(":")
    path = PRJLIB if lib == PROJECT else FPLIB + lib + ".pretty"
    fp = pcbnew.FootprintLoad(path, name)
    assert fp is not None, p["fp"]
    loaded[ref] = (fp, lib, name)

b = pcbnew.LoadBoard(PCB)
def net(name):
    n = b.FindNet(kname(name))
    if n is None:
        n = pcbnew.NETINFO_ITEM(b, kname(name)); b.Add(n)
    return n
def pt(v):
    return (round(L(v.x) - OX, 2), round(L(v.y) - OY, 2))

# ---------------------------------------------------------------- renames + removals
vphone = net("VBUS_PHONE")
old = b.FindNet("/VBUS_IN")
for t in b.GetTracks():
    if old is not None and t.GetNetname() == "/VBUS_IN":
        t.SetNet(vphone)
kill, seen = [], set()
def drop(t):
    u = t.m_Uuid.AsString()
    if u not in seen:
        seen.add(u); kill.append(t)
for t in b.GetTracks():
    n = t.GetNetname()
    if n in ("/CC1", "/CC2"):
        drop(t)                                     # old J1 -> R1/R2 routes
    if t.GetClass() == "PCB_TRACK" and {pt(t.GetStart()), pt(t.GetEnd())} in (
            {(35.4, 85.5), (36.51, 85.5)}, {(34.45, 86.45), (35.4, 85.5)}, {(38.09, 85.5), (40.25, 85.5)}):
        drop(t)                                     # FB1 moves next to the sink FETs
u13 = b.FindFootprintByReference("U13")
p22 = [p for p in u13.Pads() if p.GetNumber() == "22"][0]
for t in b.GetTracks():
    if t.GetNetname() == "GND" and t.GetClass() == "PCB_TRACK" and (p22.HitTest(t.GetStart()) or p22.HitTest(t.GetEnd())):
        drop(t)
for t in kill:
    b.Delete(t)
print("removed copper:", len(kill))

# ---------------------------------------------------------------- pad nets on existing parts
for ref in ("J1", "U1", "FB1", "U13", "R1", "R2"):
    fp = b.FindFootprintByReference(ref)
    for pad in fp.Pads():
        want = BY_REF[ref]["nets"].get(pad.GetNumber())
        if want:
            pad.SetNet(net(want))

# ---------------------------------------------------------------- J2 -> SJ-3524 in the same spot
j2 = b.FindFootprintByReference("J2")
pos, rot = j2.GetPosition(), j2.GetOrientationDegrees()
keep = {pad.GetNumber(): pad.GetNetname() for pad in j2.Pads()}
fp, lib, name = loaded["J2"]
fp.SetFPID(pcbnew.LIB_ID(lib, name))
for attr in ("Reference", "Value"):
    pass
fp.SetReference("J2"); fp.SetValue(BY_REF["J2"]["value"])
fp.SetPath(j2.GetPath())
for k in ("Sheetfile", "Sheetname", "MPN", "Description"):
    try:
        fp.SetProperty(k, j2.GetProperty(k))
    except Exception:
        pass
fp.SetProperty("MPN", BY_REF["J2"]["mpn"]); fp.SetProperty("Description", BY_REF["J2"]["desc"])
models = [j2.Models()[i] for i in range(len(j2.Models()))]
b.Delete(j2)
b.Add(fp)
fp.SetPosition(pos); fp.SetOrientationDegrees(rot)
fp.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
for pad in fp.Pads():
    want = BY_REF["J2"]["nets"].get(pad.GetNumber())
    pad.SetNet(net(want) if want else pcbnew.NETINFO_ITEM(b, ""))
fp.Reference().SetLayer(pcbnew.F_Fab)

# ---------------------------------------------------------------- moves
for ref, (x, y, r) in MOVE.items():
    f = b.FindFootprintByReference(ref)
    f.SetPosition(P(x, y)); f.SetOrientationDegrees(r)
for ref in ("R1", "R2"):
    x, y, r = NEW[ref]
    f = b.FindFootprintByReference(ref)
    f.SetPosition(P(x, y)); f.SetOrientationDegrees(r)
    f.SetProperty("Description", BY_REF[ref]["desc"])

# ---------------------------------------------------------------- new parts
keep_out = []
for ref, (x, y, r) in NEW.items():
    if ref in ("R1", "R2"):
        fp = b.FindFootprintByReference(ref)
    else:
        p = BY_REF[ref]
        fp, lib, name = loaded[ref]
        fp.SetFPID(pcbnew.LIB_ID(lib, name))
        fp.SetReference(ref); fp.SetValue(p["value"])
        fp.SetPath(pcbnew.KIID_PATH("/" + U("sym" + ref)))
        fp.SetProperty("Sheetfile", PROJECT + ".kicad_sch"); fp.SetProperty("Sheetname", "")
        if p.get("mpn"):
            fp.SetProperty("MPN", p["mpn"])
        if p.get("desc"):
            fp.SetProperty("Description", p["desc"])
        fp.Reference().SetLayer(pcbnew.F_Fab)
        fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.5), mm(0.5)))
        fp.Reference().SetTextThickness(mm(0.08))
        fp.Value().SetVisible(False)
        for pad in fp.Pads():
            n = p["nets"].get(pad.GetNumber())
            if n:
                pad.SetNet(net(n))
        b.Add(fp)
        fp.SetPosition(P(x, y)); fp.SetOrientationDegrees(r)
        if ref == "J4":
            fp.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    bb = fp.GetBoundingBox(False, False)
    keep_out.append(box(L(bb.GetX()) - OX, L(bb.GetY()) - OY, L(bb.GetRight()) - OX, L(bb.GetBottom()) - OY).buffer(0.3))
for ref, (x, y, r) in MOVE.items():
    keep_out.append(Point(x, y).buffer(2.2 if ref.startswith("H") else 1.6))

# connectors overhang the board edge: drop their silk lines near or past it (as gen_pcb2 does for J1)
keep_in = board_polygon(1.0)
for ref in ("J2", "J4"):
    fp = b.FindFootprintByReference(ref)
    for it in [i for i in fp.GraphicalItems()]:
        if it.GetLayer() == pcbnew.F_SilkS and it.GetClass() in ("FP_SHAPE", "MGRAPHIC"):
            bb = it.GetBoundingBox()
            bbp = box(L(bb.GetLeft()) - OX, L(bb.GetTop()) - OY, L(bb.GetRight()) - OX + 1e-3, L(bb.GetBottom()) - OY + 1e-3)
            if not keep_in.contains(bbp):
                fp.Remove(it)

# J4 gets the same shell keep-out rule area as J1 (no tracks or vias under the shell)
for z in list(b.Zones()):
    if z.GetZoneName() == "USB_C_SHELL":
        z2 = z.Duplicate()
        z2.Move(pcbnew.VECTOR2I(mm(NEW["J4"][0] - 32.0), 0))
        z2.SetZoneName("USB_C_SHELL_J4")
        b.Add(z2)
        break

gone, s2 = [], set()
for t in list(b.GetTracks()):
    if t.GetClass() != "PCB_VIA" or t.GetNetname() != "GND":
        continue
    u = t.m_Uuid.AsString()
    q = Point(pt(t.GetPosition())).buffer(0.25)
    if u not in s2 and any(k.intersects(q) for k in keep_out):
        s2.add(u); gone.append(t)
for t in gone:
    b.Delete(t)
pcbnew.SaveBoard(PCB, b)
print("placed", len(NEW), "| moved", list(MOVE), "| GND vias removed:", len(gone))
