"""Rev 2.5, step 1: spectrum display (U16 + D8-D87) in the right column, straight key traces.

- key traces: straight vertical lanes from the five switches into the pull-up row (R27-R31 moved to a
  1.4 mm pitch), vias to the old bottom-side routes; the +1V8_D pull-up strip and its feed follow
- display: 10 rows (bands) x 8 columns (levels) of 0402 LEDs at 2.2 x 1.2 mm, cathode on top
  * columns (SW, cathodes): a top-side trace 0.6 mm left of each LED column, fanned straight down
    into the top pins of U16
  * rows (CS, anodes): a via under each LED, one bottom-side trace per row, out to the left into
    ten bottom lanes, a via column next to U16 and short top stubs into its left pins
- U16 (IS31FL3733B, rotated 270) under the display, its supply parts around it; PVCC pin 20 reaches
  the LED supply through a short In2 track
Thin nets that are left (I2C, +1V8_D, +5V) are routed afterwards with maze.py (rev25_maze.sh)."""
import uuid
import pcbnew
from shapely.geometry import Point, LineString, box
from shapely.ops import unary_union
from pcblib import OX, OY, P, mm, zone
from design2 import BY_REF, PROJECT

OUT = "/home/claude/" + PROJECT
PCB = OUT + "/" + PROJECT + ".kicad_pcb"
PRJLIB = OUT + "/" + PROJECT + ".pretty"
FPLIB = "/usr/share/kicad/footprints/"
F, B, IN2 = pcbnew.F_Cu, pcbnew.B_Cu, pcbnew.In2_Cu
L = pcbnew.ToMM
_ns = uuid.UUID("6f1e3c2a-1d0b-4c55-9a77-2b6d3f0e9c11")


def U(key):
    return str(uuid.uuid5(_ns, "v2-" + key))


def kname(n):
    return n if (n == "GND" or n.startswith("/") or n.startswith("unconnected-")) else "/" + n


b = pcbnew.LoadBoard(PCB)


def net(name):
    n = b.FindNet(kname(name))
    if n is None:
        n = pcbnew.NETINFO_ITEM(b, kname(name))
        b.Add(n)
    return n


def pt(v):
    return (round(L(v.x) - OX, 3), round(L(v.y) - OY, 3))


NEWCU = []                                    # new copper footprint (for the GND via clean-up)


def T(n, layer, pts, w=0.15):
    for a, c in zip(pts, pts[1:]):
        if abs(a[0] - c[0]) < 1e-6 and abs(a[1] - c[1]) < 1e-6:
            continue
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(P(*a)); t.SetEnd(P(*c)); t.SetLayer(layer); t.SetWidth(mm(w)); t.SetNet(net(n))
        t.SetLocked(True)
        b.Add(t)
        NEWCU.append(LineString([a, c]).buffer(w / 2))


def V(n, at, d=0.45, drill=0.2):
    v = pcbnew.PCB_VIA(b)
    v.SetPosition(P(*at)); v.SetViaType(pcbnew.VIATYPE_THROUGH); v.SetLayerPair(F, B)
    v.SetWidth(mm(d)); v.SetDrill(mm(drill)); v.SetNet(net(n)); v.SetLocked(True)
    b.Add(v)
    NEWCU.append(Point(at).buffer(d / 2))


def padxy(ref, num):
    for p in b.FindFootprintByReference(ref).Pads():
        if p.GetNumber() == num:
            return pt(p.GetPosition())
    raise KeyError(ref + num)


# ================================================================ 1. old key copper out
def same(p, q):
    return abs(p[0] - q[0]) < 0.02 and abs(p[1] - q[1]) < 0.02


kill = {}
old_strip = [((44.5, 40.51), (50.9, 40.51)), ((47.7, 40.51), (47.7, 56.26)), ((47.7, 56.26), (46.6, 57.36))]
for t in b.GetTracks():
    n = t.GetNetname()
    u = t.m_Uuid.AsString()
    if n.startswith("/BTN_"):
        if t.GetClass() == "PCB_VIA":
            if abs(pt(t.GetPosition())[1] - 39.49) < 0.05:
                kill[u] = t
            continue
        s, e = pt(t.GetStart()), pt(t.GetEnd())
        if t.GetLayer() == F and min(s[1], e[1]) < 41.0:
            kill[u] = t                         # top-side lanes from the switches
        elif t.GetLayer() == B and (abs(s[1] - 39.49) < 0.05 or abs(e[1] - 39.49) < 0.05):
            kill[u] = t                         # first bottom segment out of each old via
    elif n == "/+1V8_D" and t.GetClass() == "PCB_TRACK" and t.GetLayer() == F:
        s, e = pt(t.GetStart()), pt(t.GetEnd())
        if any((same(s, a) and same(e, c)) or (same(s, c) and same(e, a)) for a, c in old_strip):
            kill[u] = t
for t in kill.values():
    b.Delete(t)
print("old key / strip copper removed:", len(kill))

# ================================================================ 2. key lanes
LANE = {"PREV": 44.0, "VOLUP": 45.4, "PLAY": 46.8, "VOLDN": 48.2, "NEXT": 49.6}
RES = {"PREV": "R30", "VOLUP": "R27", "PLAY": "R29", "VOLDN": "R28", "NEXT": "R31"}
for k, ref in RES.items():
    f = b.FindFootprintByReference(ref)
    f.SetPosition(P(LANE[k], 40.0)); f.SetOrientationDegrees(-90)
Y_RES, Y_VIA = 39.49, 38.6
T("BTN_PREV", F, [(42.28, 18.5), (42.28, 26.0), (44.0, 27.72), (44.0, Y_RES)])
T("BTN_VOLUP", F, [(48.78, 12.0), (48.78, 13.4), (47.48, 14.7), (47.48, 26.0), (45.4, 28.08), (45.4, Y_RES)])
T("BTN_PLAY", F, [(48.78, 18.5), (48.78, 19.7), (48.02, 20.46), (48.02, 26.0), (46.8, 27.22), (46.8, Y_RES)])
T("BTN_VOLDN", F, [(48.78, 25.0), (48.78, 26.2), (48.2, 26.78), (48.2, Y_RES)])
# NEXT sits right of the column: down, along the gap between PLAY and VOL- above the display, then down
T("BTN_NEXT", F, [(55.28, 18.5), (55.28, 19.7), (54.98, 20.0), (51.3, 20.0), (51.0, 20.3), (51.0, 25.6),
                  (49.6, 27.0), (49.6, Y_RES)])
# vias on the lanes, into the existing bottom routes towards the XMOS
BOT = {"PREV": (42.5, 40.85), "VOLUP": (45.1, 39.85), "PLAY": (44.5, 43.9), "VOLDN": (40.2, 61.3),
       "NEXT": (48.2, 43.05)}
for k, x in LANE.items():
    V("BTN_" + k, (x, Y_VIA), 0.5, 0.25)
    T("BTN_" + k, B, [(x, Y_VIA), BOT[k]])
# +1V8_D strip across the pull-ups and its feed, now between R29 and R28
T("+1V8_D", F, [(44.0, 40.51), (49.6, 40.51)])
T("+1V8_D", F, [(47.5, 40.51), (47.5, 56.46), (46.6, 57.36)], 0.2)

# ================================================================ 3. new parts
Y0, PITCH = 21.35, 2.16                        # row 0 clears SW5's courtyard; 2.16 is the via-gap minimum
XJ = [54.7 + 1.2 * j for j in range(8)]        # LED columns (level 0 ... 7)
YI = [Y0 + PITCH * i for i in range(10)]       # LED rows (band 0 ... 9)
S = YI[9] - 40.6                               # everything below the display moves with it
CX, CY = 58.1, 48.1 + S                        # U16 centre
PLACE = {
    "U16": (CX, CY, 270),
    "R42": (51.6, 55.3 + S, 0), "C76": (55.2, 56.0 + S, 0), "C77": (57.8, 52.4 + S, 0),
    "C78": (62.4, 52.6, 0), "C79": (62.75, 50.11 + S, 270), "R43": (59.9, 52.95, 270), "R44": (62.72, CY - 1.4, 0),
}
for i in range(10):
    for j in range(8):
        PLACE["D%d" % (8 + 8 * i + j)] = (XJ[j], YI[i], 270)
for ref, (x, y, r) in PLACE.items():
    p = BY_REF[ref]
    lib, name = p["fp"].split(":")
    path = PRJLIB if lib == PROJECT else FPLIB + lib + ".pretty"
    fp = pcbnew.FootprintLoad(path, name)
    assert fp is not None, p["fp"]
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    fp.SetReference(ref); fp.SetValue(p["value"])
    fp.SetPath(pcbnew.KIID_PATH("/" + U("sym" + ref)))
    fp.SetProperty("Sheetfile", PROJECT + ".kicad_sch"); fp.SetProperty("Sheetname", "")
    if p.get("mpn"):
        fp.SetProperty("MPN", p["mpn"])
    if p.get("desc"):
        fp.SetProperty("Description", p["desc"])
    fp.Reference().SetLayer(pcbnew.F_Fab)
    sz = 0.4 if ref.startswith("D") else 0.5
    fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(sz), mm(sz)))
    fp.Reference().SetTextThickness(mm(0.06))
    fp.Value().SetVisible(False)
    if ref.startswith("D"):                    # 80 LEDs: no silk outlines between them
        for it in fp.GraphicalItems():
            if it.GetLayer() == pcbnew.F_SilkS:
                it.SetLayer(pcbnew.F_Fab)
    for pad in fp.Pads():
        n = p["nets"].get(pad.GetNumber())
        if n:
            pad.SetNet(net(n))
    b.Add(fp)
    fp.SetPosition(P(x, y)); fp.SetOrientationDegrees(r)
# the U16 ground pins are tied straight into the exposed pad: no thermal spokes to count
for pad in b.FindFootprintByReference("U16").Pads():
    if pad.GetNetname() == "GND":
        pad.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

# sanity: LED cathode on top, U16 pins where the routing expects them
assert same(padxy("D8", "1"), (XJ[0], YI[0] - 0.485)), padxy("D8", "1")
for num, want in (("16", (CX - 2.95, CY - 1.0)), ("2", (CX + 1.8, CY - 2.95)), ("25", (CX - 2.2, CY + 2.95)),
                  ("37", (CX + 2.95, CY + 2.2)), ("48", (CX + 2.95, CY - 2.2))):
    assert same(padxy("U16", num), want), (num, padxy("U16", num), want)

# ================================================================ 4. display matrix
W = 0.15
COLNET = ["SPEC_SW%d" % (8 - j) for j in range(8)]
ROWNET = ["SPEC_CS%d" % (10 - i) for i in range(10)]
XC = [x - 0.6 for x in XJ]                     # column traces
# column fan into U16's top pins (SW8 ... SW4, SW3 ... SW1), inner columns turn first
PIN_X = [CX - 1.4, CX - 1.0, CX - 0.6, CX - 0.2, CX + 0.2, CX + 1.0, CX + 1.4, CX + 1.8]
YD = [y + S for y in (44.4, 44.0, 43.6, 43.2, 43.2, 43.6, 44.0, 44.4)]
PIN_Y = CY - 2.95
for j in range(8):
    for i in range(10):
        k = (XJ[j], YI[i] - 0.485)
        T(COLNET[j], F, [(XC[j], k[1]), k], W)          # cathode stub
    ys = YD[j] - abs(PIN_X[j] - XC[j])
    T(COLNET[j], F, [(XC[j], YI[0] - 0.485), (XC[j], ys), (PIN_X[j], YD[j]), (PIN_X[j], PIN_Y)], W)
# rows: anode via under every LED, a bottom trace per row, out to the left
VY = [y + 1.005 for y in YI]
for i in range(10):
    for j in range(8):
        T(ROWNET[i], F, [(XJ[j], YI[i] + 0.485), (XJ[j], VY[i])], W)
        V(ROWNET[i], (XJ[j], VY[i]))
    T(ROWNET[i], B, [(XJ[0], VY[i]), (XJ[7], VY[i])], W)
# lanes on the bottom: rows 9 ... 2 to the via column at x 53.1 next to the left pins (CS1 ... CS8),
# PVCC between rows 6 and 5, rows 1 and 0 round the corner to CS9 / CS10 on the bottom side
XV = 53.1
YV = {k: v + S for k, v in {9: 45.9, 8: 46.6, 7: 47.3, 6: 48.0, 5: 49.4, 4: 50.1, 3: 50.8, 2: 51.5,
                            1: 52.2, 0: 52.9}.items()}
LANE_X = [50.1 + 0.46 * i for i in range(10)]
JOG, YJ = 1.7, 42.0 + S
for i in range(10):
    lx = LANE_X[i]
    T(ROWNET[i], B, [(XJ[0], VY[i]), (lx, VY[i]), (lx, YJ), (lx - JOG, YJ + JOG), (lx - JOG, YV[i]),
                     (XV, YV[i])], W)
    V(ROWNET[i], (XV, YV[i]))
LEFT_PIN = {9: CY - 1.0, 8: CY - 0.6, 7: CY - 0.2, 6: CY + 0.2, 5: CY + 1.0, 4: CY + 1.4, 3: CY + 1.8, 2: CY + 2.2}
for i, yp in LEFT_PIN.items():
    dy = yp - YV[i]
    T(ROWNET[i], F, [(XV, YV[i]), (XV + abs(dy), yp), (CX - 2.95, yp)], W)
T(ROWNET[1], F, [(XV, YV[1]), (CX - 2.2, YV[1]), (CX - 2.2, CY + 2.95)], W)
T(ROWNET[0], F, [(XV, YV[0]), (CX - 1.8, YV[0]), (CX - 1.8, CY + 2.95)], W)

# ================================================================ 5. U16 power, ground and control
# PVCC pin 20: via in the column, a small In2 copper island (In2 is planes only) to the LED supply
YP = CY + 0.6
V("LED_5V", (XV, YP))
T("LED_5V", F, [(XV, YP), (CX - 2.95, YP)], W)
isl = LineString([(XV, YP), (53.9, YP), (53.9, 54.05 + S), (54.25, 54.4 + S)]).buffer(0.3, join_style=2)
zone(b, net("LED_5V"), IN2, [(round(x, 3), round(y, 3)) for x, y in list(isl.exterior.coords)[:-1]],
     clearance=0.2, min_w=0.2, priority=3, name="LED_5V_IN2")
V("LED_5V", (54.25, 54.4 + S))
# LED supply on top: R42 -> C76, C77 at PVCC pin 29, C78 at AVCC / DVCC
c76 = padxy("C76", "1")
T("LED_5V", F, [padxy("R42", "2"), (c76[0], padxy("R42", "2")[1]), c76], 0.3)
T("LED_5V", F, [(54.25, 54.4 + S), (54.25, padxy("R42", "2")[1])], 0.3)
c77 = padxy("C77", "1")
T("LED_5V", F, [(CX - 0.6, CY + 2.95), (CX - 0.6, c77[1] - 0.25), c77], 0.2)
T("LED_5V", F, [c77, (c77[0], 53.6 + S), (54.6, 53.6 + S), (54.25, 53.95 + S), (54.25, 54.4 + S)], 0.3)
T("LED_5V", F, [(CX + 2.95, CY + 2.2), (61.7, CY + 2.2)], W)
T("LED_5V", F, [(CX + 2.95, CY + 1.8), (61.7, CY + 1.8)], W)
c78 = padxy("C78", "1")
T("LED_5V", F, [(61.7, CY + 1.8), (61.7, c78[1] - 0.3), c78], 0.2)
T("LED_5V", F, [c78, (c78[0], 53.9 + S), (c77[0] + 0.3, 53.9 + S), (c77[0], 53.6 + S)], 0.3)
# R_EXT, VIO, SDB, I2C stubs
T("SPEC_RSET", F, [(CX + 1.8, CY + 2.95), padxy("R43", "1")], W)
c79 = padxy("C79", "1")
T("+1V8_D", F, [(CX + 2.95, CY + 1.4), (61.9, CY + 1.4), (62.03, c79[1]), c79], W)
r44 = padxy("R44", "2")
T("+1V8_D", F, [r44, (63.3, r44[1] + 0.07), (63.3, c79[1] - 0.3), (63.0, c79[1]), c79], W)
T("SPEC_SDB", F, [(CX + 2.95, CY - 1.4), padxy("R44", "1")], W)
T("I2C_SCL", F, [(CX + 2.95, CY + 0.2), (61.9, CY + 0.2), (62.25, CY - 0.15)], W)
V("I2C_SCL", (62.25, CY - 0.15))
T("I2C_SDA", F, [(CX + 2.95, CY + 0.6), (62.35, CY + 0.6), (62.5, CY + 0.75)], W)
V("I2C_SDA", (62.5, CY + 0.75))
# ground pins straight into the exposed pad
EP = 2.0
for num in ("5", "12", "34", "43", "44", "47", "48"):
    x, y = padxy("U16", num)
    dx, dy = x - CX, y - CY
    if abs(dx) > abs(dy):                      # left / right side
        inner = (CX + (2.525 if dx > 0 else -2.525), y)
        end = (CX + (EP if dx > 0 else -EP), max(CY - EP, min(CY + EP, y)))
    else:
        inner = (x, CY + (2.525 if dy > 0 else -2.525))
        end = (max(CX - EP, min(CX + EP, x)), CY + (EP if dy > 0 else -EP))
    T("GND", F, [(x, y), inner, end], 0.2)

# ================================================================ 6. GND stitching vias out of the way
keep_out = unary_union(NEWCU).buffer(0.2)
for ref in PLACE:
    bb = b.FindFootprintByReference(ref).GetBoundingBox(False, False)
    keep_out = keep_out.union(box(L(bb.GetX()) - OX, L(bb.GetY()) - OY, L(bb.GetRight()) - OX,
                                  L(bb.GetBottom()) - OY).buffer(0.3))
for k, x in LANE.items():                      # the moved pull-ups
    keep_out = keep_out.union(box(x - 0.6, 39.0, x + 0.6, 41.0))
gone = []
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_VIA" and t.GetNetname() == "GND":
        if keep_out.intersects(Point(pt(t.GetPosition())).buffer(L(t.GetWidth()) / 2)):
            gone.append(t)
print("GND vias removed at:", [pt(t.GetPosition()) for t in gone])
for t in gone:
    b.Delete(t)
pcbnew.SaveBoard(PCB, b)
print("placed", len(PLACE), "parts | GND vias removed:", len(gone))
