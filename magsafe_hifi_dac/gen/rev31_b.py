"""Rev 3.1, step B: the spectrum display redrawn for 0603 LEDs.

Same 10 x 8 grid, 2.35 x 3.75 mm (was 3.8), moved 0.3 mm left so the right column keeps 2 mm from
the edge and 0.5 mm down to clear H2 (all still inside the case's display window). The 0603 pads reach 0.79 mm from the LED centre (0402:
0.49), so the column traces move to 0.95 mm left of each LED and the row vias to 1.6 mm below it
(no via in a pad). Rows and columns reach U16 exactly as in rev 3.0: column runs 0.3 mm lower,
row lanes 0.3 mm further left.
Input: /tmp/r31_a.kicad_pcb  Output: /tmp/r31_b.kicad_pcb"""
from rev30lib import Board, F, B
from pcblib import P

bd = Board("/tmp/r31_a.kicad_pcb")
b = bd.b
T, V = bd.T, bd.V
XJ = [44.9 + 2.35 * j for j in range(8)]
YI = [8.5 + 3.75 * i for i in range(10)]          # row 0 clear of H2's courtyard
PD = 0.7875                                      # 0603 LED pad centre from the LED centre
CX, CY = 53.4, 49.2
W, CH = 0.15, 0.3
COLNET = ["SPEC_SW%d" % (8 - j) for j in range(8)]
ROWNET = ["SPEC_CS%d" % (10 - i) for i in range(10)]
gone = bd.delete_net_copper(COLNET + ROWNET)
for i in range(10):
    for j in range(8):
        f = bd.fp("D%d" % (8 + 8 * i + j))
        f.SetPosition(P(XJ[j], YI[i])); f.SetOrientationDegrees(270)
assert abs(bd.padxy("D8", "1")[1] - (YI[0] - PD)) < 0.01, bd.padxy("D8", "1")
# columns (cathodes)
XC = [x - 0.95 for x in XJ]
PIN_X = [CX - 1.4, CX - 1.0, CX - 0.6, CX - 0.2, CX + 0.2, CX + 1.0, CX + 1.4, CX + 1.8]
YH = [45.5, 45.1, 44.7, 44.3, 44.3, 44.7, 45.1, 45.5]
PIN_Y = CY - 2.95
for j in range(8):
    for i in range(10):
        T(COLNET[j], F, [(XC[j], YI[i] - PD), (XJ[j], YI[i] - PD)], W)
    sgn = 1 if PIN_X[j] > XC[j] else -1
    T(COLNET[j], F, [(XC[j], YI[0] - PD), (XC[j], YH[j] - CH), (XC[j] + sgn * CH, YH[j]),
                     (PIN_X[j] - sgn * CH, YH[j]), (PIN_X[j], YH[j] + CH), (PIN_X[j], PIN_Y)], W)
# rows (anodes)
VY = [y + 1.6 for y in YI]
LX = [41.7 + 0.3 * i for i in range(10)]
XV = 48.8
YV = {9: 47.0, 8: 47.7, 7: 48.4, 6: 49.1, 5: 50.5, 4: 51.2, 3: 51.9, 2: 52.6, 1: 53.3, 0: 54.0}
for i in range(10):
    for j in range(8):
        T(ROWNET[i], F, [(XJ[j], YI[i] + PD), (XJ[j], VY[i])], W)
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
bd.save("/tmp/r31_b.kicad_pcb")
print("display redrawn; old matrix items removed:", gone)
