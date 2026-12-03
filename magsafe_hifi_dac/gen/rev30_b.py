"""Rev 3.0, step B: the larger spectrum display at the top right (x 44.5-62, y 7.2-43) and U16 under it.

- 10 rows (bands) x 8 columns (levels) of 0402 LEDs at 2.35 x 3.8 mm, cathode on top, red column at
  the board edge
  * columns (SW, cathodes): a top trace 0.6 mm left of each LED column; below the matrix the inner
    columns turn first into U16's top pins (horizontal runs 0.4 mm apart)
  * rows (CS, anodes): a via under every LED, a bottom trace per row, out to the left into a
    staircase of ten bottom lanes (row 0 outermost), east under the matrix's corner into a via column
    left of U16 and short top stubs into its left pins; rows 1 and 0 go round to CS9 / CS10 below
- U16 (rotated 270 as before) at (53.4, 49.2); PVCC pin 20 through a small In2 island to the LED
  supply; supply / R_EXT / VIO / SDB parts around it, all at least 2 mm from the board edge
Output: /tmp/r30_b.kicad_pcb (I2C, +1V8_D, +5V and LED_5V leftovers are maze-routed later)."""
import pcbnew
from shapely.geometry import LineString
from rev30lib import Board, F, B, IN2
from pcblib import zone, P

bd = Board("/tmp/r30_a.kicad_pcb")
b = bd.b
T, V = bd.T, bd.V

XJ = [45.2 + 2.35 * j for j in range(8)]        # LED columns (level 0 ... 7)
YI = [8.0 + 3.8 * i for i in range(10)]         # LED rows (band 0 ... 9)
CX, CY = 53.4, 49.2
PLACE = {"U16": (CX, CY, 270),
         "R42": (50.6, 56.4, 0), "C76": (54.4, 56.4, 0), "C77": (52.8, 54.3, 270),
         "C78": (58.0, 51.6, 0), "C79": (58.0, 50.5, 0), "R43": (55.2, 54.3, 270), "R44": (58.0, 48.0, 0)}
for i in range(10):
    for j in range(8):
        PLACE["D%d" % (8 + 8 * i + j)] = (XJ[j], YI[i], 270)
for ref, (x, y, r) in PLACE.items():
    if ref == "C76":                             # now a 0603 (22 uF / 6.3 V)
        bd.swap_fp(ref, x, y, r)
        continue
    f = bd.fp(ref)
    f.SetPosition(P(x, y)); f.SetOrientationDegrees(r)


def same(p, q):
    return abs(p[0] - q[0]) < 0.02 and abs(p[1] - q[1]) < 0.02


assert same(bd.padxy("D8", "1"), (XJ[0], YI[0] - 0.485)), bd.padxy("D8", "1")
for num, want in (("16", (CX - 2.95, CY - 1.0)), ("2", (CX + 1.8, CY - 2.95)), ("25", (CX - 2.2, CY + 2.95)),
                  ("37", (CX + 2.95, CY + 2.2)), ("48", (CX + 2.95, CY - 2.2)), ("29", (CX - 0.6, CY + 2.95)),
                  ("35", (CX + 1.8, CY + 2.95))):
    assert same(bd.padxy("U16", num), want), (num, bd.padxy("U16", num), want)
for ref, num, want in (("C77", "1", (52.8, 53.79)), ("R43", "1", (55.2, 53.79)), ("C78", "1", (57.49, 51.6)),
                       ("R44", "1", (57.49, 48.0))):
    got = bd.padxy(ref, num)
    assert abs(got[0] - want[0]) < 0.06 and abs(got[1] - want[1]) < 0.06, (ref, got, want)

W = 0.15
COLNET = ["SPEC_SW%d" % (8 - j) for j in range(8)]
ROWNET = ["SPEC_CS%d" % (10 - i) for i in range(10)]
XC = [x - 0.6 for x in XJ]
# ---------------------------------------------------------------- columns
PIN_X = [CX - 1.4, CX - 1.0, CX - 0.6, CX - 0.2, CX + 0.2, CX + 1.0, CX + 1.4, CX + 1.8]
YH = [45.2, 44.8, 44.4, 44.0, 44.0, 44.4, 44.8, 45.2]   # horizontal run of each column
PIN_Y = CY - 2.95
CH = 0.3
for j in range(8):
    for i in range(10):
        k = (XJ[j], YI[i] - 0.485)
        T(COLNET[j], F, [(XC[j], k[1]), k], W)
    sgn = 1 if PIN_X[j] > XC[j] else -1
    T(COLNET[j], F, [(XC[j], YI[0] - 0.485), (XC[j], YH[j] - CH), (XC[j] + sgn * CH, YH[j]),
                     (PIN_X[j] - sgn * CH, YH[j]), (PIN_X[j], YH[j] + CH), (PIN_X[j], PIN_Y)], W)
# ---------------------------------------------------------------- rows
VY = [y + 1.005 for y in YI]
LX = [42.0 + 0.3 * i for i in range(10)]
XV = 48.8
YV = {9: 47.0, 8: 47.7, 7: 48.4, 6: 49.1, 5: 50.5, 4: 51.2, 3: 51.9, 2: 52.6, 1: 53.3, 0: 54.0}
for i in range(10):
    for j in range(8):
        T(ROWNET[i], F, [(XJ[j], YI[i] + 0.485), (XJ[j], VY[i])], W)
        V(ROWNET[i], (XJ[j], VY[i]))
    T(ROWNET[i], B, [(XJ[7], VY[i]), (LX[i] + CH, VY[i]), (LX[i], VY[i] + CH), (LX[i], YV[i] - CH),
                     (LX[i] + CH, YV[i]), (XV, YV[i])], W)
    V(ROWNET[i], (XV, YV[i]))
LEFT_PIN = {9: CY - 1.0, 8: CY - 0.6, 7: CY - 0.2, 6: CY + 0.2, 5: CY + 1.0, 4: CY + 1.4, 3: CY + 1.8, 2: CY + 2.2}
for i, yp in LEFT_PIN.items():
    dy = yp - YV[i]
    T(ROWNET[i], F, [(XV, YV[i]), (XV + abs(dy), yp), (CX - 2.95, yp)], W)
T(ROWNET[1], F, [(XV, YV[1]), (50.5, YV[1]), (CX - 2.2, 52.6), (CX - 2.2, CY + 2.95)], W)
T(ROWNET[0], F, [(XV, YV[0]), (51.0, YV[0]), (CX - 1.8, 53.4), (CX - 1.8, CY + 2.95)], W)

# ---------------------------------------------------------------- U16 power, ground, control
YP = CY + 0.6                                    # PVCC pin 20
V("LED_5V", (XV, YP))
T("LED_5V", F, [(XV, YP), (CX - 2.95, YP)], W)
ISL_END = (52.0, 55.75)                          # touches R42's LED_5V pad
isl = LineString([(XV, YP), (50.0, YP), (50.0, ISL_END[1]), ISL_END]).buffer(0.3, join_style=2)
zone(b, bd.net("LED_5V"), IN2, [(round(x, 3), round(y, 3)) for x, y in list(isl.exterior.coords)[:-1]],
     clearance=0.2, min_w=0.2, priority=3, name="LED_5V_IN2")
V("LED_5V", ISL_END)
c77, c76, r42 = bd.padxy("C77", "1"), bd.padxy("C76", "1"), bd.padxy("R42", "2")
T("LED_5V", F, [(CX - 0.6, CY + 2.95), c77], 0.2)                       # PVCC pin 29 -> C77
XL5 = c76[0]
T("LED_5V", F, [c77, (XL5 - 0.3, c77[1]), (XL5, c77[1] + 0.3), c76], 0.3)
T("LED_5V", F, [r42, c76], 0.3)
c78 = bd.padxy("C78", "1")
T("LED_5V", F, [(CX + 2.95, CY + 2.2), (c78[0], CY + 2.2), c78], W)      # AVCC pin 37
T("LED_5V", F, [(CX + 2.95, CY + 1.8), (56.95, CY + 1.8), (56.95, CY + 2.2)], W)   # DVCC pin 38
T("SPEC_RSET", F, [(CX + 1.8, CY + 2.95), bd.padxy("R43", "1")], W)
c79 = bd.padxy("C79", "1")
T("+1V8_D", F, [(CX + 2.95, CY + 1.4), (c79[0], CY + 1.4), c79], W)     # VIO pin 39
T("SPEC_SDB", F, [(CX + 2.95, CY - 1.4), (56.9, CY - 1.4), (57.1, bd.padxy("R44", "1")[1]), bd.padxy("R44", "1")], W)
T("I2C_SDA", F, [(CX + 2.95, CY + 0.6), (59.0, CY + 0.6), (59.4, CY + 1.0)], W)
V("I2C_SDA", (59.4, CY + 1.0))
T("I2C_SCL", F, [(CX + 2.95, CY + 0.2), (60.2, CY + 0.2), (60.5, CY - 0.1)], W)
V("I2C_SCL", (60.5, CY - 0.1))
EP = 2.0
for num in ("5", "12", "34", "43", "44", "47", "48"):
    x, y = bd.padxy("U16", num)
    dx, dy = x - CX, y - CY
    if abs(dx) > abs(dy):
        inner = (CX + (2.525 if dx > 0 else -2.525), y)
        end = (CX + (EP if dx > 0 else -EP), max(CY - EP, min(CY + EP, y)))
    else:
        inner = (x, CY + (2.525 if dy > 0 else -2.525))
        end = (max(CX - EP, min(CX + EP, x)), CY + (EP if dy > 0 else -EP))
    T("GND", F, [(x, y), inner, end], 0.2)
for pad in bd.fp("U16").Pads():
    if pad.GetNetname() == "GND":
        pad.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
# GND vias for the small parts' ground pads
for ref, at in (("C77", (52.0, 54.78)), ("R43", (55.2, 55.3)), ("C78", (59.1, 52.3)), ("C79", (59.1, 50.9)),
                ):
    V("GND", at)
T("GND", F, [bd.padxy("C77", "2"), (52.0, 54.78)], 0.25)
T("GND", F, [bd.padxy("R43", "2"), (55.2, 55.3)], 0.25)
T("GND", F, [bd.padxy("C78", "2"), (59.1, 51.95), (59.1, 52.3)], 0.25)
T("GND", F, [bd.padxy("C79", "2"), (58.8, 50.5), (59.1, 50.8), (59.1, 50.9)], 0.25)
T("GND", F, [bd.padxy("C76", "2"), (55.2, 55.3)], 0.3)
# C43 / C18 ground vias sat on the new bottom lanes: one shared via north of the lanes instead
GV = (45.4, 46.3)
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_VIA" and t.GetNetname() == "GND":
        q = bd.pt(t.GetPosition())
        if any(abs(q[0] - a) < 0.05 and abs(q[1] - c) < 0.05 for a, c in ((43.78, 46.25), (46.03, 51.75), (46.66, 51.65))):
            b.Delete(t)
for t in list(b.GetTracks()):
    if t.GetClass() != "PCB_VIA" and t.GetNetname() == "GND":
        s_, e_ = bd.pt(t.GetStart()), bd.pt(t.GetEnd())
        if any(abs(q[0] - a) < 0.05 and abs(q[1] - c) < 0.05 for q in (s_, e_)
               for a, c in ((43.78, 46.25), (46.03, 51.75), (46.66, 51.65))):
            b.Delete(t)
V("GND", GV)
g43 = [bd.padxy("C43", n) for n in ("1", "2") if bd.pad("C43", n).GetNetname() == "GND"][0]
g18 = [bd.padxy("C18", n) for n in ("1", "2") if bd.pad("C18", n).GetNetname() == "GND"][0]
T("GND", F, [g43, (GV[0], g43[1]), GV], 0.25)
T("GND", F, [g18, (GV[0], g18[1] - abs(g18[0] - GV[0])), GV], 0.25)
print("C43 GND", g43, "C18 GND", g18)
bd.save("/tmp/r30_b.kicad_pcb")
print("display placed and routed")
