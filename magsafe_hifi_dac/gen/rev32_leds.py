"""Rev 3.2: the status LED becomes three 0603 LEDs (red D7, green D89, blue D90; the Cree RGB part is
out of stock at LCSC) in the same corner under U15.

Three columns at x = 58.56 / 60.03 / 61.50 (the right one keeps its pads 2.0 mm from the board
edge, the rev 3.0 edge band) straight below the expander's LED pins (4, 5, 6): the LED
on top (cathode up, wired straight to its pin), its resistor below (anode side), and a +3V3_USB bus
along the resistors' lower pads to a new via on the existing B.Cu +3V3_USB line. The old via above the
RGB LED, the old LED nets' copper and the old resistor positions go.
python3 rev32_leds.py SRC DST"""
import sys, shutil
import pcbnew
from rev30lib import Board, F, B
from rev31lib import PRO

SRC, DST = sys.argv[1], sys.argv[2]
shutil.copy(PRO, SRC.replace(".kicad_pcb", ".kicad_pro"))
bd = Board(SRC)
b = bd.b

OLD_NETS = {"/LED_R", "/LED_G", "/LED_B", "/LED_RK", "/LED_GK", "/LED_BK"}
gone = 0
for t in list(b.GetTracks()):
    n = t.GetNetname()
    kill = n in OLD_NETS
    if n == "/+3V3_USB":
        if t.GetClass() == "PCB_VIA":
            kill = bd.pt(t.GetPosition()) == (58.733, 67.5051)
        elif t.GetLayer() == F:
            kill = {bd.pt(t.GetStart()), bd.pt(t.GetEnd())} & {(58.733, 67.5051), (58.899, 67.6711), (58.95, 68.3)} != set()
    if kill:
        b.Delete(t); gone += 1
print("removed", gone)

XS = {"R": 58.56, "G": 60.03, "B": 61.50}
YL, YR = 66.34, 69.31
# the bus leaves R38's lower pad at 45 deg up-left and meets the B.Cu +3V3_USB diagonal
# (x + y = 126.4161) there: the new via
yb = YR + 0.825
vx = (126.4161 + (XS["R"] - yb)) / 2
VIA = (round(vx, 4), round(126.4161 - vx, 4))
# split the B.Cu +3V3_USB diagonal where the new via goes
for t in list(b.GetTracks()):
    if t.GetClass() != "PCB_VIA" and t.GetNetname() == "/+3V3_USB" and t.GetLayer() == B:
        s, e = bd.pt(t.GetStart()), bd.pt(t.GetEnd())
        if {s, e} == {(58.733, 67.6831), (48.2432, 78.1729)}:
            w = pcbnew.ToMM(t.GetWidth())
            b.Delete(t)
            bd.T("+3V3_USB", B, [(58.733, 67.6831), VIA, (48.2432, 78.1729)], w=w)
            break
else:
    raise SystemExit("B.Cu +3V3_USB diagonal not found")
bd.V("+3V3_USB", VIA)

# parts: LEDs cathode (pad 1) up, resistors pad 1 (anode net) up -> orientation -90
bd.swap_fp("D7", XS["R"], YL, -90)
bd.new_fp("D89", XS["G"], YL, -90)
bd.new_fp("D90", XS["B"], YL, -90)
for ref, c in (("R38", "R"), ("R39", "G"), ("R40", "B")):
    bd.swap_fp(ref, XS[c], YR, -90)
for ref in ("D7", "D89", "D90", "R38", "R39", "R40"):
    print(ref, [(p.GetNumber(), p.GetNetname(), bd.padxy(ref, p.GetNumber())) for p in bd.fp(ref).Pads()])

T = bd.T
# expander pins -> cathodes
T("LED_R", F, [(59.075, 64.4), (59.075, 64.85), (XS["R"], 64.85 + 59.075 - XS["R"]), bd.padxy("D7", "1")])
T("LED_G", F, [(59.725, 64.4), (59.725, 64.85), (XS["G"], 64.85 + XS["G"] - 59.725), bd.padxy("D89", "1")])
T("LED_B", F, [(60.375, 64.4), (60.375, 64.85), (XS["B"] - 0.35, 64.85), (XS["B"], 65.2), bd.padxy("D90", "1")])
# anode -> resistor
for d, r, n in (("D7", "R38", "LED_RA"), ("D89", "R39", "LED_GA"), ("D90", "R40", "LED_BA")):
    T(n, F, [bd.padxy(d, "2"), bd.padxy(r, "1")])
# +3V3_USB bus along the resistors' lower pads, then to the via
T("+3V3_USB", F, [bd.padxy("R40", "2"), bd.padxy("R39", "2"), bd.padxy("R38", "2"), VIA], w=0.2)
print("bus y", yb)
print("courtyard overlaps:", bd.overlaps(["D7", "D89", "D90", "R38", "R39", "R40"]))
bd.save(DST)
shutil.copy(PRO, DST.replace(".kicad_pcb", ".kicad_pro"))

# ---- second pass (after the first DRC): the SDA corner below R40, and the LEDs' side silk lines
bd = Board(DST)
b = bd.b
for t in list(b.GetTracks()):
    if t.GetClass() != "PCB_VIA" and t.GetNetname() == "/I2C_SDA" and t.GetLayer() == F:
        ends = {bd.pt(t.GetStart()), bd.pt(t.GetEnd())}
        if ends in ({(60.0544, 70.7565), (61.9913, 70.7565)}, {(61.9913, 70.7565), (63.2369, 69.5109)}):
            b.Delete(t)
bd.T("I2C_SDA", F, [(60.0544, 70.7565), (62.55, 70.7565), (63.2369, 70.0684), (63.2369, 69.5109)])
cut = 0
for ref in ("D7", "D89", "D90"):
    f = bd.fp(ref)
    for g in list(f.GraphicalItems()):
        if g.GetLayer() == pcbnew.F_SilkS and hasattr(g, "GetStart"):
            s, e = bd.pt(g.GetStart()), bd.pt(g.GetEnd())
            if abs(s[0] - e[0]) < 1e-3 and abs(s[1] - e[1]) > 1.5:      # the long side lines (vertical now)
                f.Remove(g); cut += 1
            elif abs(s[1] - e[1]) < 1e-3:                               # cathode bar: shorten, the bars touched
                lo, hi = sorted((s[0], e[0]))
                g.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(lo + 0.15 + 100), pcbnew.FromMM(s[1] + 50)))
                g.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(hi - 0.15 + 100), pcbnew.FromMM(s[1] + 50)))
                g.SetLocalCoord()                                         # KiCad 7: keep it on save
print("LED side silk lines removed:", cut)
bd.save(DST)
