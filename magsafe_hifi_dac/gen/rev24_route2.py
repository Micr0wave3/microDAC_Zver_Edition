"""Rev 2.4, step 3: short hand-placed signal copper (LED block, CC stubs, jack detect, VBUS_CHG vias)."""
import pcbnew
from pcblib import OX, OY, P, mm
from design2 import PROJECT

PCB = "/home/claude/%s/%s.kicad_pcb" % (PROJECT, PROJECT)
b = pcbnew.LoadBoard(PCB)
F, B = pcbnew.F_Cu, pcbnew.B_Cu
L = pcbnew.ToMM


def net(n):
    x = b.FindNet(n if (n == "GND" or n.startswith("/")) else "/" + n)
    assert x is not None, n
    return x


def pad(ref, num):
    for p in b.FindFootprintByReference(ref).Pads():
        if p.GetNumber() == num:
            v = p.GetPosition()
            return (round(L(v.x) - OX, 4), round(L(v.y) - OY, 4))
    raise KeyError(ref + num)


def T(n, layer, pts, w=0.15):
    for a, c in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(P(*a)); t.SetEnd(P(*c)); t.SetLayer(layer); t.SetWidth(mm(w)); t.SetNet(net(n)); t.SetLocked(True)
        b.Add(t)


def V(n, at, d=0.5, drill=0.25):
    v = pcbnew.PCB_VIA(b)
    v.SetPosition(P(*at)); v.SetViaType(pcbnew.VIATYPE_THROUGH); v.SetLayerPair(F, B)
    v.SetWidth(mm(d)); v.SetDrill(mm(drill)); v.SetNet(net(n)); v.SetLocked(True)
    b.Add(v)


# ---------------------------------------------------------------- CC pins -> their 330 pF caps
T("CC1", F, [pad("U14", "24"), (51.6, 80.0), pad("C63", "1")], 0.25)
T("CC2", F, [pad("U14", "25"), (53.2, 81.2), pad("C64", "1")], 0.25)

# ---------------------------------------------------------------- charger VBUS pads into the In2 island
T("VBUS_CHG", F, [pad("D2", "2"), pad("C73", "1")], 0.5)
V("VBUS_CHG", (58.9, 73.75), 0.6, 0.3); V("VBUS_CHG", (58.9, 75.3), 0.6, 0.3)
T("VBUS_CHG", F, [(58.9, 73.75), (58.9, 75.3)], 0.5)
T("VBUS_CHG", F, [pad("C72", "1"), pad("C73", "1")], 0.5)
T("VBUS_CHG", F, [pad("R35", "1"), (60.0, 75.0)], 0.25)
V("VBUS_CHG", (60.7, 81.0), 0.6, 0.3)
T("VBUS_CHG", F, [(60.7, 81.0), pad("C71", "1")], 0.4)

# ---------------------------------------------------------------- expander -> resistors -> RGB LED
r4, r5, r6 = pad("U15", "4"), pad("U15", "5"), pad("U15", "6")
bot = r4[1] + 0.74                                          # bottom end of the 1.48 mm long pads
T("LED_R", F, [r4, (r4[0], bot), pad("R38", "2")])
T("LED_G", F, [r5, (r5[0], bot), pad("R39", "2")])
T("LED_B", F, [r6, (r6[0], bot), pad("R40", "2")])
d2, d3, d4 = pad("D7", "2"), pad("D7", "3"), pad("D7", "4")
T("LED_RK", F, [pad("R38", "1"), (59.95, 66.95), (59.95, d2[1]), d2])
T("LED_GK", F, [pad("R39", "1"), (60.45, 66.95), (60.45, d3[1]), d3])
T("LED_BK", F, [pad("R40", "1"), d4])
r3 = pad("U15", "3")
T("EXP_RST_N", F, [r3, (r3[0], bot), pad("R37", "1")])
v1 = pad("U15", "1")
T("+1V8_D", F, [pad("C74", "1"), (v1[0], pad("C74", "1")[1]), v1], 0.2)
T("+1V8_D", F, [pad("R37", "2"), (v1[0], 65.5), (v1[0], bot)], 0.2)
v16 = pad("U15", "16")
T("+3V3_USB", F, [pad("C75", "1"), (v16[0], pad("C75", "1")[1]), v16], 0.2)
V("GND", (55.7, 63.0)); T("GND", F, [(55.7, 63.0), pad("C74", "2")], 0.25)      # before the I2C runs box it in

# ---------------------------------------------------------------- jack detect
# U13 pin 22 sits between pin 21's pad and the FLYC_VCP via: leave diagonally between them
T("HP_DET", F, [pad("U13", "22"), (20.6, 44.82), (20.40, 45.10), (20.2, 45.45), (20.2, 47.55), (15.6, 47.55)])
T("HP_DET", F, [pad("R41", "1"), (18.8, 47.55)])
V("HP_DET", (15.6, 47.6))
T("HP_DET", B, [(15.6, 47.6), (9.2, 41.2), (7.3, 41.2)])
V("HP_DET", (7.3, 41.2))
T("HP_DET", F, [(7.3, 41.2), pad("J2", "TN")], 0.25)
# pull-up to the DAC's VP rail: via next to R41, back side under the charge-pump vias, via, then a
# short stub square onto the existing VP track (joining it at a right angle leaves no copper sliver)
V("+3V3_VP", (19.7, 46.24)); V("+3V3_VP", (22.9, 46.24))
T("+3V3_VP", F, [pad("R41", "2"), (19.7, 46.24)], 0.2)
T("+3V3_VP", B, [(19.7, 46.24), (22.9, 46.24)], 0.2)
T("+3V3_VP", F, [(22.9, 46.24), (23.16, 45.98)], 0.2)

pcbnew.SaveBoard(PCB, b)
print("signal stubs added")
