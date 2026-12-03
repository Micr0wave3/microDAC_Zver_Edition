"""Rev 3.0, step E: the headset-mic ADC (U17, TLV320ADC3120) between the jack and the DAC's supplies.

- the DAC's bit / frame clock lines used to cut diagonally through this corner; they now run east
  along the notch side and turn north at x 23.6 / 24.0 into their vias (the LRCK via moves 0.6 mm),
  which leaves a clear 8 x 6 mm patch for U17, right above them
- U17: inputs face the jack, BCLK / FSYNC tap the clock runs just below, supplies / references
  north, DREG east; the mic line comes straight across from the sleeve pad on top
- SDOUT and U17's own I2C (port 4F) run to the XMOS as a three-line bus (maze-routed)
Output: /tmp/r30_e.kicad_pcb"""
import pcbnew
from rev30lib import Board, F, B, clean_stitching
from pcblib import P

bd = Board("/tmp/r30_d.kicad_pcb")
b = bd.b
T, V = bd.T, bd.V


def same(p, q, tol=0.01):
    return abs(p[0] - q[0]) < tol and abs(p[1] - q[1]) < tol


# ---------------------------------------------------------------- clock lines re-run
XLR, YLV = 24.15, 54.6                  # LRCK's new north run and via
kill = [((21.386, 53.2045), (14.1844, 60.4061)), ((23.5961, 53.2045), (21.386, 53.2045)),
        ((14.4953, 60.4933), (20.9865, 54.0021)), ((20.9865, 54.0021), (23.616, 54.0021))]
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_VIA":
        if t.GetNetname() == "/DAC_LRCK" and same(bd.pt(t.GetPosition()), (23.616, 54.0021)):
            b.Delete(t)
        continue
    s, e = bd.pt(t.GetStart()), bd.pt(t.GetEnd())
    if t.GetNetname() in ("/DAC_SCLK", "/DAC_LRCK") and any((same(s, a) and same(e, c)) or (same(s, c) and same(e, a))
                                                          for a, c in kill):
        b.Delete(t)
    elif t.GetNetname() == "/DAC_LRCK" and t.GetLayer() == B and same(s, (23.616, 54.0021)):
        t.SetStart(P(XLR, YLV))
    elif t.GetNetname() == "/DAC_LRCK" and t.GetLayer() == B and same(e, (23.616, 54.0021)):
        t.SetEnd(P(XLR, YLV))
YS, YL = 59.3, 59.8
T("DAC_SCLK", F, [(14.1844, 60.4061), (14.1844, YS + 0.3), (14.4844, YS), (18.9, YS), (23.3, YS), (23.6, YS - 0.3),
                  (23.6, 53.2045)])
T("DAC_LRCK", F, [(14.4953, 60.4933), (14.4953, YL + 0.3), (14.7953, YL), (20.8, YL), (XLR - 0.3, YL), (XLR, YL - 0.3),
                  (XLR, YLV)])
V("DAC_LRCK", (XLR, YLV))

# ---------------------------------------------------------------- +5V to U5 under the block
# the U5 -> U7 +5V link ran diagonally through the patch; it now drops to the bottom under U5
plus = [((18.7801, 50.3065), (21.1646, 52.691)), ((21.1646, 52.691), (24.9644, 52.691)),
        ((18.7801, 49.1606), (18.7801, 50.3065))]
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_VIA" or t.GetNetname() != "/+5V":
        continue
    s_, e_ = bd.pt(t.GetStart()), bd.pt(t.GetEnd())
    if any((same(s_, a) and same(e_, c)) or (same(s_, c) and same(e_, a)) for a, c in plus):
        b.Delete(t)
VA, VB = (19.0, 49.7), (22.4, 52.691)
T("+5V", F, [(18.7801, 49.1606), (18.7801, 49.7), (18.7801, 50.3065)], 0.2)
T("+5V", F, [(18.7801, 49.7), VA], 0.2)
V("+5V", VA)
T("+5V", B, [VA, (20.6, VA[1]), (21.2, 50.3), (21.2, 52.15), (21.5, 52.45), (22.16, 52.45), VB], 0.25)
V("+5V", VB)
T("+5V", F, [VB, (24.9644, 52.691)], 0.2)

# ---------------------------------------------------------------- U17 and its parts
PL = {"U17": (19.3, 56.2, 0),
      "R45": (15.0, 53.3, 270), "R46": (16.2, 55.0, 0), "C80": (16.2, 56.0, 0), "C81": (16.65, 57.4, 270),
      "C91": (18.35, 52.6, 90), "C90": (19.45, 52.6, 90), "C86": (20.55, 52.6, 90), "C83": (21.65, 52.6, 90),
      "C88": (21.95, 55.0, 90), "C85": (21.95, 57.75, 90), "D88": (12.8, 52.7, 0)}
for ref, (x, y, r) in PL.items():
    bd.new_fp(ref, x, y, r)
pd = lambda r, n: bd.padxy(r, n)
print({n: pd("U17", n) for n in ("1", "6", "12", "16", "19")}, pd("C91", "1"), pd("C81", "1"), pd("C88", "1"), pd("C85", "1"))
W = 0.15
# mic line straight across from the sleeve pad, onto the input network
s_pad = pd("J2", "S")
r46, c80 = pd("R46", "1"), pd("C80", "1")
T("HP_MIC", F, [s_pad, (15.5, s_pad[1]), (r46[0], s_pad[1] + 0.32), r46, c80], 0.2)
T("HP_MIC", F, [pd("R45", "2"), (pd("R45", "2")[0], s_pad[1])], 0.2)
d1 = pd("D88", "1")
T("HP_MIC", F, [(d1[0], s_pad[1]), d1], 0.2)
d2 = pd("D88", "2")
T("GND", F, [d2, (d2[0], d2[1] - 0.55)], 0.25)
V("GND", (d2[0], d2[1] - 0.55))
# inputs: IN1P <- R46 (remote sense), IN1M to ground, IN2P <- C80 (mic), IN2M <- C81
p1, p3, p4 = pd("U17", "1"), pd("U17", "3"), pd("U17", "4")
r46b, c80b, c81a = pd("R46", "2"), pd("C80", "2"), pd("C81", "1")
T("ADC_IN1P", F, [r46b, (17.0, r46b[1]), (17.4, p1[1]), p1], W)
T("ADC_IN2P", F, [c80b, (17.06, c80b[1]), (17.26, p3[1]), p3], W)
T("ADC_IN2M", F, [p4, (17.1, p4[1]), (16.9, p4[1] + 0.2), c81a], W)
c81g = pd("C81", "2")
T("GND", F, [c81g, (c81g[0], c81g[1] + 0.7)], 0.25)
V("GND", (c81g[0], c81g[1] + 0.7))
# references / supplies north
p19, p18, p17, p16 = (pd("U17", n) for n in ("19", "18", "17", "16"))
c91, c90, c86, c83 = (pd(r, "1") for r in ("C91", "C90", "C86", "C83"))
T("MIC_BIAS", F, [p19, (p19[0], 53.9), (c91[0], 53.35), c91], W)
T("ADC_VREF", F, [p18, (p18[0], 53.6), (c90[0], 53.45), c90], W)
T("ADC_AREG", F, [p17, (p17[0], 53.85), (c86[0] - 0.25, 53.85), (c86[0], 53.6), c86], W)
T("+3V3_VP", F, [p16, (p16[0], 54.25), (c83[0] - 0.35, 54.25), (c83[0], 53.9), c83], W)
r45a = pd("R45", "1")
T("MIC_BIAS", F, [r45a, (r45a[0] + 0.26, c91[1]), c91], W)
g = [pd(r, "2") for r in ("C91", "C90", "C86", "C83")]
for q in g:
    T("GND", F, [q, (q[0], 51.75)], 0.25)
T("GND", F, [(g[0][0], 51.75), (g[3][0], 51.75), (21.8, 51.83)], 0.25)     # joins C56's ground via
V("GND", (19.0, 51.75))
# DREG and IOVDD caps east / south-east
p14, c88a = pd("U17", "14"), pd("C88", "1")
T("ADC_DREG", F, [p14, (21.5, p14[1]), (21.7, c88a[1] + 0.12), c88a], W)
c88g = pd("C88", "2")
T("GND", F, [c88g, (22.65, c88g[1])], 0.25)
V("GND", (22.65, c88g[1]))
c85g = pd("C85", "2")
T("GND", F, [c85g, (22.65, c85g[1] + 0.3), (22.65, 57.9)], 0.25)
V("GND", (22.65, 57.9))
# BCLK straight down into the SCLK run; FSYNC through a via to the LRCK run
p7 = pd("U17", "7")
T("DAC_SCLK", F, [p7, (p7[0], YS)])
p8 = pd("U17", "8")
FV = (20.8, 58.75)
T("DAC_LRCK", F, [p8, (p8[0], FV[1] - 0.1), (p8[0] + 0.1, FV[1]), FV])
V("DAC_LRCK", FV)
T("DAC_LRCK", B, [FV, (FV[0], YL)])
V("DAC_LRCK", (FV[0], YL))
# IOVDD under the bottom pins to C85
p9, c85 = pd("U17", "9"), pd("C85", "1")
T("+1V8_D", F, [p9, (p9[0], 58.3), (c85[0], 58.3), c85], 0.15)
# exposed pad to ground, ground pins into the pad
ex, ey = pd("U17", "21")
for dx, dy in ((-0.45, -0.45), (0.45, 0.45)):
    V("GND", (ex + dx, ey + dy), 0.45, 0.2)
for num in ("2", "5", "10", "15", "20"):
    x, y = pd("U17", num)                       # straight in along the pin
    if abs(x - ex) > abs(y - ey):
        T("GND", F, [(x, y), (ex + (0.6 if x > ex else -0.6), y)], 0.2)
    else:
        T("GND", F, [(x, y), (x, ey + (0.6 if y > ey else -0.6))], 0.2)
for pad in bd.fp("U17").Pads():
    if pad.GetNetname() == "GND":
        pad.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
# dead end of the rev 2.5 pull-up strip feed: via + bottom stub
for t in list(b.GetTracks()):
    if t.GetNetname() != "/+1V8_D":
        continue
    if t.GetClass() == "PCB_VIA":
        if any(same(bd.pt(t.GetPosition()), q, 0.03) for q in ((46.6, 57.36), (46.6, 60.11))):
            b.Delete(t)
    else:
        q = (bd.pt(t.GetStart()), bd.pt(t.GetEnd()))
        if any(same(x, y, 0.03) for x in q for y in ((46.6, 57.36), (46.6, 60.11))):
            b.Delete(t)
clean_stitching(bd, refs=set(PL) | {"U16", "R42", "R43", "R44", "C76", "C77", "C78", "C79", "J1", "J2", "J4", "D5", "D6", "R41"}
                | {"SW%d" % i for i in range(1, 6)} | {"R%d" % i for i in range(27, 32)} | {"D%d" % i for i in range(8, 88)})
bd.save("/tmp/r30_e.kicad_pcb")
print("ADC block placed;", bd.overlaps(refs=set(PL)))
