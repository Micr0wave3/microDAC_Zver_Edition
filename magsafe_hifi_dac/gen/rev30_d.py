"""Rev 3.0, step D: fan-out of the sealed USB-C receptacles and the 4-pole jack.

USB-C (Amphenol 124019772112A, two staggered pad rows 0.5 mm pitch): the B row can't escape through
the A row, so
  * VBUS: B4/B9 tie diagonally to A9/A4 between the rows, A4/A9 go up to In2 power vias
  * J1 D+: XMOS-side ESD (U1) -> via -> bottom -> via under B6; A6 ties to B6 on top
  * J1 D-: U1 -> via -> bottom -> via under B7; A7 goes up to a via that joins the bottom D- run
  * CC1 leaves A5 upwards, CC2 drops from B5 to a via under the row (routed on by the maze router)
Jack (PJ31060-I, mouth into the notch): HP_L / HP_R leave U13's left pins upwards (the only way past
the charge-pump parts), run left above C52 and drop on the jack's right: HP_L under the jack body to
the tip pad, HP_R into ring 1. D5 / D6 on the drops, R41 back by U13.
Output: /tmp/r30_d.kicad_pcb"""
import pcbnew
from rev30lib import Board, F, B, IN2
from pcblib import P

bd = Board("/tmp/r30_c.kicad_pcb")
b = bd.b
T, V = bd.T, bd.V


def ab(ref, num):
    return bd.padxy(ref, num)


# ---------------------------------------------------------------- USB-C common: VBUS and GND
def usb_vbus(ref, net, vias_l, vias_r):
    a4, a9, b4, b9 = ab(ref, "A4"), ab(ref, "A9"), ab(ref, "B4"), ab(ref, "B9")
    T(net, F, [b9, (b9[0], b9[1] - 0.475), (a4[0], a4[1] + 0.375), a4], 0.2)
    T(net, F, [b4, (b4[0], b4[1] - 0.475), (a9[0], a9[1] + 0.375), a9], 0.2)
    T(net, F, [a4, (a4[0], a4[1] - 0.9)], 0.25)
    T(net, F, [(a4[0], a4[1] - 0.9), vias_l[0]], 0.4)
    T(net, F, [a9, (a9[0], a9[1] - 0.9)], 0.25)
    T(net, F, [(a9[0], a9[1] - 0.9), vias_r[0]], 0.4)
    for vl in (vias_l, vias_r):
        for k, v in enumerate(vl):
            V(net, v, 0.6, 0.3)
            if k:
                T(net, F, [vl[k - 1], v], 0.5)


def usb_gnd(ref):
    for num in ("B1", "B12"):
        p = ab(ref, num)
        T("GND", F, [p, (p[0], p[1] + 0.95)], 0.25)
        V("GND", (p[0], p[1] + 0.95))


# ---------------------------------------------------------------- J4: charger, power + CC only
usb_vbus("J4", "VBUS_CHG", [(16.2, 88.75), (15.5, 88.4)], [(19.8, 88.75), (20.4, 88.2)])
usb_gnd("J4")
a5 = ab("J4", "A5")
r1 = ab("R1", "1")
T("CHG_CC1", F, [a5, (a5[0], 87.3), (r1[0], 87.3 - abs(a5[0] - r1[0])), r1], 0.15)
b5 = ab("J4", "B5")
V("CHG_CC2", (b5[0], 92.45))
T("CHG_CC2", F, [b5, (b5[0], 92.45)], 0.15)
T("CHG_CC2", B, [(b5[0], 92.45), (19.6, 92.45), (21.3, 90.75), (21.3, 87.0), (20.8, 86.5)], 0.15)
V("CHG_CC2", (20.8, 86.5))
r2 = ab("R2", "1")
T("CHG_CC2", F, [(20.8, 86.5), (r2[0] + 0.5, r2[1]), r2], 0.15)

# ---------------------------------------------------------------- J1: phone, USB 2.0 HS
usb_vbus("J1", "VBUS_PHONE", [(30.2, 88.75), (29.5, 88.4)], [(33.8, 88.75)])
usb_gnd("J1")
a5 = ab("J1", "A5")
CC1V = (33.8, 87.3)
T("CC1", F, [a5, (a5[0], 87.6), (a5[0] + 0.3, 87.3), CC1V], 0.15)
V("CC1", CC1V)
b5 = ab("J1", "B5")
CC2V = (b5[0] + 0.25, 93.05)
T("CC2", F, [b5, (b5[0] + 0.25, b5[1] + 0.725), CC2V], 0.15)
V("CC2", CC2V)
# D+: U1 pin 6 -> via -> bottom -> via under B6; A6 ties to B6 on top
u6 = ab("U1", "6")
DPV, B6V = (32.9, 86.1), (ab("J1", "B6")[0], 92.45)
T("USB_DP", F, [u6, (u6[0], 85.75), DPV], 0.25)
V("USB_DP", DPV)
T("USB_DP", B, [DPV, (DPV[0], 91.95), (B6V[0], 92.35), B6V], 0.2)
V("USB_DP", B6V)
b6, a6 = ab("J1", "B6"), ab("J1", "A6")
T("USB_DP", F, [B6V, b6], 0.2)
T("USB_DP", F, [b6, (b6[0] - 0.08, 91.05), (a6[0] + 0.05, 90.65), a6], 0.12)
# D-: U1 pin 4 -> via -> bottom down past the rows -> via under B7; A7 up to a via on the bottom run
u4 = ab("U1", "4")
DMV, B7V, A7V = (u4[0], 85.25), (ab("J1", "B7")[0], 92.45), (ab("J1", "A7")[0], 88.6)
T("USB_DM", F, [u4, DMV], 0.25)
V("USB_DM", DMV)
T("USB_DM", B, [DMV, (31.3, 85.9), (31.3, 88.6), (31.3, 92.05), (B7V[0], 92.25), B7V], 0.2)
V("USB_DM", B7V)
T("USB_DM", F, [B7V, ab("J1", "B7")], 0.2)
T("USB_DM", F, [ab("J1", "A7"), A7V], 0.2)
V("USB_DM", A7V)
T("USB_DM", B, [A7V, (31.3, 88.6)], 0.2)
# the VBUS_PHONE In2 island reaches down to J1's new power vias
for z in b.Zones():
    if z.GetZoneName() == "VBUS_PHONE_IN2":
        ol = z.Outline()
        for k in range(ol.TotalVertices()):
            v = ol.CVertex(k)
            x, y = bd.pt(v)
            if abs(y - 88.3) < 0.01 and 28.0 < x < 36.0:
                ol.SetVertex(k, P(x, 89.3))

# ---------------------------------------------------------------- headphone outputs
W = 0.25
l14, r16 = ab("U13", "14"), ab("U13", "16")
XL, XR = 13.5, 14.0                      # drops beside the jack
YL, YR = 38.5, 39.0                      # runs above C52 / C50
T("HP_L", F, [l14, (18.9, l14[1]), (18.6, l14[1] - 0.3), (18.6, YL + 0.3), (18.3, YL), (XL + 0.3, YL),
              (XL, YL + 0.3), (XL, 47.4), (XL - 0.3, 47.7), (3.6, 47.7), ab("J2", "T")], W)
r1p = ab("J2", "R1")
T("HP_R", F, [r16, (18.5, r16[1]), (18.2, r16[1] - 0.3), (18.2, YR + 0.3), (17.9, YR), (XR + 0.3, YR),
              (XR, YR + 0.3), (XR, r1p[1] - 0.3), (XR - 0.3, r1p[1]), r1p], W)
# ESD diodes on the drops (pad 1 on the line, pad 2 to a ground via)
f = bd.fp("D5"); f.SetPosition(P(15.5, YL - 0.9)); f.SetOrientationDegrees(90)     # on HP_L's run
f = bd.fp("D6"); f.SetPosition(P(XR + 1.0, 49.0)); f.SetOrientationDegrees(0)       # on HP_R's drop
p1, p2 = ab("D5", "1"), ab("D5", "2")
T("HP_L", F, [p1, (p1[0], YL)], 0.25)
T("GND", F, [p2, (p2[0], p2[1] - 0.7)], 0.3)
V("GND", (p2[0], p2[1] - 0.7))
p1, p2 = ab("D6", "1"), ab("D6", "2")
T("HP_R", F, [p1, (XR, p1[1])], 0.25)
T("GND", F, [p2, (p2[0] + 0.75, p2[1])], 0.3)
V("GND", (p2[0] + 0.75, p2[1]))
# jack ground ring (R2): two vias beside the pad, under the jack body
r2p = ab("J2", "R2")
for gv in ((r2p[0] + 2.2, r2p[1] - 0.4), (r2p[0] + 2.2, r2p[1] + 0.5)):
    T("GND", F, [r2p, gv], 0.4)
    V("GND", gv, 0.6, 0.3)
# plug detect: U13 pin 22's stub -> via -> bottom -> via above the tip-switch pad
DETV1, DETV2 = (15.6, 47.55), (3.6, 43.4)
V("HP_DET", DETV1)
T("HP_DET", B, [DETV1, (15.6, 43.4), DETV2], 0.15)
V("HP_DET", DETV2)
tn = ab("J2", "TN")
T("HP_DET", F, [DETV2, (DETV2[0], tn[1])], 0.2)
f = bd.fp("R41"); f.SetPosition(P(18.0, 46.4)); f.SetOrientationDegrees(90)
for ref in ("J1", "J4"):
    for pad in bd.fp(ref).Pads():
        if pad.GetNumber() == "S1":
            pad.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
bd.save("/tmp/r30_d.kicad_pcb")
print("connectors and headphone routing done; D5", ab("D5", "1"), ab("D5", "2"), "D6", ab("D6", "1"), ab("D6", "2"))
