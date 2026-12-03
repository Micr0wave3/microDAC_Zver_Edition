"""Rev 2.3, step 2: put the five media buttons and their pull-ups on the board.

Cross in the empty band at the top of the front side (vol+ top, vol- bottom, play centre,
prev left, next right), 6.5 mm centre to centre. Pull-ups in a column halfway between the
buttons and the XMOS. Switch pad 2 sits in the front ground pour. GND stitching vias that
land under a new part are removed. Routing is done afterwards with maze.py."""
import pcbnew
from shapely.geometry import Point, box
from pcblib import OX, OY, P, mm
from design2 import BY_REF, PROJECT

OUT = "/home/claude/" + PROJECT
PCB = OUT + "/" + PROJECT + ".kicad_pcb"
PRJLIB = OUT + "/" + PROJECT + ".pretty"
FPLIB = "/usr/share/kicad/footprints/"

import uuid
_ns = uuid.UUID("6f1e3c2a-1d0b-4c55-9a77-2b6d3f0e9c11")
def U(key):
    return str(uuid.uuid5(_ns, "v2-" + key))

def kname(name):
    return name if name == "GND" or name.startswith("/") else "/" + name

POSE = {
    "SW1": (51.0, 12.0, 0), "SW3": (51.0, 18.5, 0), "SW2": (51.0, 25.0, 0),
    "SW4": (44.5, 18.5, 0), "SW5": (57.5, 18.5, 0),
}
# pull-ups in a row, pad 1 (button net) up towards the buttons, pad 2 (+1V8_D) down towards the regulator
# west to east in the order the lines arrive from the XMOS and leave for the buttons:
# prev (R30), vol+ (R27), play (R29), vol- (R28), next (R31)
for i, ref in enumerate(["R30", "R27", "R29", "R28", "R31"]):
    POSE[ref] = (44.5 + 1.6 * i, 40.0, 270)

# load every footprint before anything is deleted from the board (SWIG lifetime)
loaded = {}
for ref in POSE:
    p = BY_REF[ref]
    lib, name = p["fp"].split(":")
    path = PRJLIB if lib == PROJECT else FPLIB + lib + ".pretty"
    fp = pcbnew.FootprintLoad(path, name)
    assert fp is not None, p["fp"]
    loaded[ref] = (fp, lib, name)

b = pcbnew.LoadBoard(PCB)
for ref in POSE:
    assert b.FindFootprintByReference(ref) is None, ref + " already on the board"

def net(name):
    n = b.FindNet(kname(name))
    if n is None:
        n = pcbnew.NETINFO_ITEM(b, kname(name)); b.Add(n)
    return n

# XMOS pins that were unconnected-(...) get the button nets
u9 = b.FindFootprintByReference("U9")
want = {k: v for k, v in BY_REF["U9"]["nets"].items() if v and v.startswith("BTN_")}
for pad in u9.Pads():
    if pad.GetNumber() in want:
        pad.SetNet(net(want[pad.GetNumber()]))

keep_out = []
for ref, (x, y, r) in POSE.items():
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
    for it in fp.GraphicalItems():
        if it.GetClass() in ("FP_TEXT", "PCB_TEXT") and it.GetLayer() == pcbnew.F_Fab and "REFERENCE" in it.GetShownText().upper():
            it.SetVisible(False)
    for pad in fp.Pads():
        n = p["nets"].get(pad.GetNumber())
        if n:
            pad.SetNet(net(n))
    b.Add(fp)
    fp.SetPosition(P(x, y)); fp.SetOrientationDegrees(r)
    cy = fp.GetCourtyard(pcbnew.F_CrtYd) if hasattr(fp, "GetCourtyard") else None
    bb = fp.GetBoundingBox(False, False)
    keep_out.append(box(pcbnew.ToMM(bb.GetX()) - OX, pcbnew.ToMM(bb.GetY()) - OY,
                        pcbnew.ToMM(bb.GetRight()) - OX, pcbnew.ToMM(bb.GetBottom()) - OY).buffer(0.35))

# GND stitching vias under the new parts
gone, seen = [], set()
for t in list(b.GetTracks()):
    if t.GetClass() != "PCB_VIA" or t.GetNetname() != "GND":
        continue
    u = t.m_Uuid.AsString()
    if u in seen:
        continue
    q = Point(pcbnew.ToMM(t.GetPosition().x) - OX, pcbnew.ToMM(t.GetPosition().y) - OY).buffer(0.25)
    if any(k.intersects(q) for k in keep_out):
        seen.add(u); gone.append(t)
for t in gone:
    b.Delete(t)
pcbnew.SaveBoard(PCB, b)
print("placed:", ", ".join(POSE), "| GND vias removed:", len(gone))
print("U9:", {p.GetNumber(): p.GetNetname() for p in u9.Pads() if p.GetNumber() in want})
