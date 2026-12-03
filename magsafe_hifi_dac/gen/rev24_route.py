"""Rev 2.4, step 2: hand-placed copper for the charge-through block.

Power paths, the TPS25751 fan-out, the sink FET pair, J4 / J1 VBUS and the two In2 power islands.
The thin signal nets are routed afterwards with maze.py (rev24_maze.sh)."""
import pcbnew
from pcblib import OX, OY, P, mm, zone
from design2 import PROJECT

PCB = "/home/claude/%s/%s.kicad_pcb" % (PROJECT, PROJECT)
b = pcbnew.LoadBoard(PCB)
F, B, IN2 = pcbnew.F_Cu, pcbnew.B_Cu, pcbnew.In2_Cu
L = pcbnew.ToMM


def net(n):
    k = n if (n == "GND" or n.startswith("/")) else "/" + n
    x = b.FindNet(k)
    assert x is not None, n
    return x


def pad(ref, num):
    f = b.FindFootprintByReference(ref)
    for p in f.Pads():
        if p.GetNumber() == num:
            v = p.GetPosition()
            return (round(L(v.x) - OX, 4), round(L(v.y) - OY, 4))
    raise KeyError(ref + num)


def T(n, layer, pts, w):
    for a, c in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(P(*a)); t.SetEnd(P(*c)); t.SetLayer(layer); t.SetWidth(mm(w)); t.SetNet(net(n))
        t.SetLocked(True)
        b.Add(t)


def V(n, at, d=0.5, drill=0.25):
    v = pcbnew.PCB_VIA(b)
    v.SetPosition(P(*at)); v.SetViaType(pcbnew.VIATYPE_THROUGH); v.SetLayerPair(F, B)
    v.SetWidth(mm(d)); v.SetDrill(mm(drill)); v.SetNet(net(n)); v.SetLocked(True)
    b.Add(v)


# a 0.5 um leftover of the old VBUS -> FB1 stub
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_TRACK" and t.GetLength() < mm(0.01):
        b.Delete(t)

# ------------------------------------------------------------------ U14 (TPS25751) fan-out
x26 = pad("U14", "26")[1]                      # bottom pad row y
# phone VBUS (pins 26/27) straight down into three 0.6 mm vias to the In2 island
T("VBUS_PHONE", F, [(53.8, x26), (53.8, 81.3), (53.85, 81.9), (53.85, 83.6)], 0.6)
for y in (81.9, 82.75, 83.6):
    V("VBUS_PHONE", (53.85, y), 0.6, 0.3)
# charger VBUS / PP5V (pins 28/29) down, then into three vias to the other island
T("VBUS_CHG", F, [(54.6, x26), (54.6, 81.35), (55.15, 81.9), (55.15, 83.6)], 0.6)
for y in (81.9, 82.75, 83.6):
    V("VBUS_CHG", (55.15, y), 0.6, 0.3)
# GND pins stub straight into the exposed pad
for num in ("3", "5", "7"):
    x, y = pad("U14", num); T("GND", F, [(x, y), (55.8, y)], 0.2)
for num in ("10", "11", "12", "13", "14", "15"):
    x, y = pad("U14", num); T("GND", F, [(x, y), (x, 77.4)], 0.2)
x, y = pad("U14", "16"); T("GND", F, [(x, y), (x + 0.25, y + 0.3), (x + 0.25, 77.4)], 0.2)   # clear of pin 17
for num in ("18", "22", "23"):
    x, y = pad("U14", num); T("GND", F, [(x, y), (53.4, y)], 0.2)
for num in ("30", "31"):
    x, y = pad("U14", num); T("GND", F, [(x, y), (x, 79.8)], 0.2)
for x in (53.9, 54.6, 55.3):                    # thermal vias in the exposed pad
    for y in (77.9, 78.6, 79.3):
        V("GND", (x, y))
# right side: LDO_3V3 cap + ADCIN1 divider, LDO_1V5 cap, GPIO1 charger-detect divider
T("PD_LDO3V3", F, [pad("U14", "1"), (57.8, 80.0), (57.8, pad("C65", "1")[1])], 0.25)
T("PD_LDO3V3", F, [(57.8, pad("R32", "1")[1]), pad("R32", "1")], 0.25)
T("PD_ADCIN1", F, [pad("U14", "2"), (pad("R32", "2")[0], 79.6), pad("R32", "2")], 0.15)
T("PD_ADCIN1", F, [pad("R32", "2"), (pad("R33", "1")[0], pad("R32", "2")[1] + 0.52), pad("R33", "1")], 0.15)
T("PD_LDO1V5", F, [pad("U14", "4"), pad("C66", "1")], 0.25)
T("CHG_DET", F, [pad("U14", "6"), (58.6, 78.0), (59.0, 77.6), pad("R36", "1")], 0.15)
T("CHG_DET", F, [pad("R36", "1"), pad("R35", "2")], 0.15)
# VIN_3V3 (pin 32) to its cap and to a via for the +3V3_USB feed on the back
T("+3V3_USB", F, [pad("U14", "32"), (56.0, 81.1), (56.2, 81.4), pad("C67", "1")], 0.3)
V("+3V3_USB", (57.05, 81.25))
T("+3V3_USB", F, [(57.05, 81.25), (56.2, 81.4)], 0.3)
# left side: VSYS sense, both gates
T("VSYS", F, [pad("U14", "19"), (51.6, 78.0)], 0.2)
T("VSYS", F, [(51.6, 78.0), (51.1, 78.0), (51.1, 74.3), (52.7, 74.3), pad("FB1", "1")], 0.3)
T("VSYS", F, [pad("Q2", "2"), (51.1, pad("Q2", "2")[1])], 0.3)
T("PD_GATE_VSYS", F, [pad("U14", "20"), (pad("Q2", "1")[0], 78.4), pad("Q2", "1")], 0.2)
T("PD_GATE_VBUS", F, [pad("U14", "21"), (pad("Q1", "1")[0], 78.8), pad("Q1", "1")], 0.2)
# sink path: drains joined on top, Q1 source to the phone VBUS island
T("SINK_MID", F, [pad("Q1", "3"), pad("Q2", "3")], 0.5)
T("VBUS_PHONE", F, [pad("Q1", "2"), (47.6, 77.1), (47.6, 76.3)], 0.4)
V("VBUS_PHONE", (47.6, 77.1)); V("VBUS_PHONE", (47.6, 76.3))
# VSYS node: FB1 -> +5V, the two 22 uF caps, the charger Schottky
T("+5V", F, [pad("FB1", "2"), (51.95, 72.35), (52.11, 71.527)], 0.3)     # onto the +5V diagonal, clear of L2
T("VSYS", F, [pad("FB1", "1"), pad("C68", "1"), pad("C69", "1")], 0.4)
T("VSYS", F, [pad("D2", "1"), pad("C68", "1")], 0.4)
# negative-transient Schottky + VBUS cap, one via to the island (clear of the J3 lines on B.Cu)
T("VBUS_PHONE", F, [pad("D1", "1"), (45.35, 79.85)], 0.5)
V("VBUS_PHONE", (45.35, 79.85), 0.6, 0.3)
T("VBUS_PHONE", F, [pad("C62", "1"), pad("D1", "1")], 0.4)

# ------------------------------------------------------------------ J1 TVS, J4 charger port
T("VBUS_PHONE", F, [(34.45, 86.45), (35.4, 85.5), pad("D3", "1")], 0.4)
a4, a9 = pad("J4", "A4"), pad("J4", "A9")
T("VBUS_CHG", F, [a4, (a4[0], 86.35)], 0.5)
T("VBUS_CHG", F, [a9, (a9[0], 86.6), (a9[0] + 0.25, 86.35)], 0.5)
for at in ((a4[0], 86.35), (a4[0] - 0.75, 85.6), (a9[0] + 0.25, 86.35), (a9[0] + 0.95, 85.65)):
    V("VBUS_CHG", at, 0.6, 0.3)
T("VBUS_CHG", F, [(a4[0], 86.35), (a4[0] - 0.75, 85.6)], 0.5)
T("VBUS_CHG", F, [(a9[0] + 0.25, 86.35), (a9[0] + 0.95, 85.65)], 0.5)
T("VBUS_CHG", F, [(a4[0], 86.35), (a4[0], 85.0), pad("D4", "1")], 0.4)
T("CHG_CC1", F, [pad("J4", "A5"), pad("R1", "1")], 0.2)
T("CHG_CC2", F, [pad("J4", "B5"), pad("R2", "1")], 0.2)
T("GND", F, [pad("R1", "2"), pad("R2", "2")], 0.25)
T("GND", F, [((pad("R1", "2")[0] + pad("R2", "2")[0]) / 2, 86.0), (18.25, 85.3), pad("D4", "2")], 0.25)
V("GND", (18.25, 85.3))

# ------------------------------------------------------------------ In2 power islands
# phone VBUS: J1's VBUS vias -> along above J3 -> U14 via column, with a finger up to Q1's source
VP = [(28.85, 83.9), (36.0, 83.9), (38.6, 82.4), (44.6, 82.4), (44.6, 79.2), (46.9, 79.2), (46.9, 75.6),
      (48.25, 75.6), (48.25, 81.2), (54.3, 81.2), (54.3, 88.7), (35.4, 88.7), (35.4, 88.3), (28.85, 88.3)]
zone(b, net("VBUS_PHONE"), IN2, VP, clearance=0.2, min_w=0.2, priority=3, name="VBUS_PHONE_IN2")
# charger VBUS: J4 -> strip under J1 and J3 -> up the right column (left of H4) -> U14, R35, D2, bulk caps
VC = [(12.6, 84.6), (24.6, 84.6), (24.6, 89.95), (56.3, 89.95), (56.3, 88.2), (54.75, 88.2), (54.75, 81.2),
      (57.4, 81.2), (57.4, 75.4), (56.9, 75.4), (56.9, 73.6), (59.0, 73.6), (59.0, 70.9), (63.6, 70.9),
      (63.6, 88.2), (58.0, 88.2), (58.0, 94.6), (13.0, 94.6), (12.6, 94.2)]
zone(b, net("VBUS_CHG"), IN2, VC, clearance=0.2, min_w=0.2, priority=3, name="VBUS_CHG_IN2")

pcbnew.SaveBoard(PCB, b)
print("hand copper + In2 islands added")
