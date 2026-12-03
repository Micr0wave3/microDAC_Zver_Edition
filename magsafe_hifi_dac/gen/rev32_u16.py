"""Rev 3.2: the LED matrix driver U16 becomes the IS31FL3737B (QFN-40 5x5, at LCSC) in place of the
IS31FL3733B (QFN-48 6x6, not at LCSC).

The 3737B's pins run in the same order as the 3733B's, so with the same rotation every display line
keeps its side of the chip: SW1-SW8 on top (same x as before), CS1-CS5 on the left, CS6-CS10 on the
bottom, I2C and supplies on the right. The chip moves up 0.4 mm (centre 53.4, 48.8) so the left-side
CS pins line up with the existing via column at x = 48.8 and the top pads still end short of the SW8
line at y = 45.5. Kept: the via column and the B.Cu buses behind it, the SW lines (they already end
inside the new pads). Laid again by hand: the CS fan from the vias to the new pads, the GND pins
(short stubs into the exposed pad), PVCC / VCC / VIO, SDA, SCL, SDB and ISET. C77 moves down 0.1 mm to
clear the lowest CS line.
python3 rev32_u16.py SRC DST"""
import sys, shutil
import pcbnew
from rev30lib import Board, F
from rev31lib import PRO

SRC, DST = sys.argv[1], sys.argv[2]
shutil.copy(PRO, SRC.replace(".kicad_pcb", ".kicad_pro"))
bd = Board(SRC)
b = bd.b
L = pcbnew.ToMM


def inbox(p, x0, y0, x1, y1):
    return x0 <= p[0] <= x1 and y0 <= p[1] <= y1


def seg_key(t):
    return (bd.pt(t.GetStart()), bd.pt(t.GetEnd()))


# ---------------------------------------------------------------- old copper off
gone = []
DEL_EXACT = {   # (net, start, end) of segments that served the old pads (either direction)
    ("/LED_5V", (48.8, 49.8), (50.45, 49.8)),
    ("/LED_5V", (52.8, 52.15), (52.8, 53.5616)), ("/LED_5V", (52.8, 53.5616), (52.85, 53.6116)),
    ("/LED_5V", (56.35, 51.0), (56.35, 51.4)), ("/LED_5V", (56.35, 53.6348), (56.35, 51.4)),
    ("/LED_5V", (55.56, 54.43), (56.35, 53.63)), ("/LED_5V", (53.666, 54.4276), (55.5572, 54.4276)),
    ("/LED_5V", (52.85, 53.6116), (53.666, 54.4276)), ("/LED_5V", (58.4788, 53.1371), (56.35, 53.0)),
    ("/+1V8_D", (56.35, 50.6), (57.52, 50.6)), ("/+1V8_D", (57.52, 50.6), (57.52, 50.5)),
    ("/+1V8_D", (57.61, 50.3), (57.52, 50.5)),
    ("/I2C_SDA", (57.75, 49.8), (56.35, 49.8)), ("/I2C_SCL", (56.35, 49.4), (60.2, 49.4)),
    ("/SPEC_SDB", (56.35, 47.8), (57.0554, 47.8)),
}
want = {(n, tuple(sorted([a, c]))) for n, a, c in DEL_EXACT}
for t in list(b.GetTracks()):
    n = t.GetNetname()
    if t.GetClass() == "PCB_VIA":
        q = bd.pt(t.GetPosition())
        if n == "GND" and inbox(q, 50.2, 45.9, 56.7, 52.3):
            gone.append(t)
        continue
    s, e = seg_key(t)
    if n.startswith("/SPEC_CS") and t.GetLayer() == F and inbox(s, 48.7, 46, 54, 54.5) and inbox(e, 48.7, 46, 54, 54.5):
        gone.append(t)
    elif n == "GND" and (inbox(s, 50.2, 45.9, 56.7, 52.3) or inbox(e, 50.2, 45.9, 56.7, 52.3)):
        gone.append(t)
    elif (n, tuple(sorted([s, e]))) in want:
        gone.append(t)
        want.discard((n, tuple(sorted([s, e]))))
assert not want, want
for t in gone:
    b.Delete(t)
print("removed", len(gone), "old items")

# ---------------------------------------------------------------- new footprint, C77 down 0.1 mm
f = bd.swap_fp("U16", 53.4, 48.8, -90)
pad = {p.GetNumber(): bd.padxy("U16", p.GetNumber()) for p in f.Pads() if p.GetNumber()}
for n in ("1", "9", "11", "15", "20", "21", "25", "26", "30", "31", "34", "35", "40"):
    print("pad", n, pad[n])
assert pad["15"] == (50.9625, 48.6) and pad["21"] == (51.6, 51.2375) and pad["31"] == (55.8375, 50.6), pad
print("C77 drag ends:", bd.drag("C77", 0, 0.1))

# ---------------------------------------------------------------- new copper
X = 50.9625      # left pad centres
XR = 55.8375     # right pad centres
T = bd.T
# CS fan: via column x = 48.8 (unchanged) -> pads
T("SPEC_CS1", F, [(48.8, 47.0), (50.4, 48.6), (X, 48.6)])
T("SPEC_CS2", F, [(48.8, 47.7), (50.1, 49.0), (X, 49.0)])
T("SPEC_CS3", F, [(48.8, 48.4), (49.8, 49.4), (X, 49.4)])
T("SPEC_CS4", F, [(48.8, 49.1), (49.5, 49.8), (X, 49.8)])
T("LED_5V", F, [(48.8, 49.8), (49.2, 50.2), (X, 50.2)], w=0.2)            # PVCC pin 19 from the In2 island
T("SPEC_CS5", F, [(48.8, 50.5), (48.9, 50.6), (X, 50.6)])
T("SPEC_CS6", F, [(48.8, 51.2), (49.05, 51.45), (51.6, 51.45)])
T("SPEC_CS7", F, [(48.8, 51.9), (52.0, 51.9), (52.0, 51.3)])
T("SPEC_CS8", F, [(48.8, 52.6), (49.15, 52.25), (52.4, 52.25), (52.4, 51.3)])
T("SPEC_CS9", F, [(48.8, 53.3), (49.5, 52.6), (52.8, 52.6), (52.8, 51.3)])
T("SPEC_CS10", F, [(48.8, 54.0), (49.85, 52.95), (53.2, 52.95), (53.2, 51.3)])
# PVCC pin 26 -> C77; VCC pin 31 -> C78 and on to C77
c77 = bd.padxy("C77", "1")
T("LED_5V", F, [(53.6, 51.3), (53.6, c77[1]), c77], w=0.2)
T("LED_5V", F, [(XR, 50.6), (56.6, 50.6), (56.6, 53.0), bd.padxy("C78", "1")], w=0.2)
T("LED_5V", F, [(56.6, 53.0), (56.6, 53.6), (55.8, 54.4), (53.6, 54.4), (53.6, c77[1])], w=0.2)
# VIO, I2C, SDB, ISET
T("+1V8_D", F, [(XR, 50.2), (57.5, 50.2), (57.61, 50.3)])
T("I2C_SDA", F, [(XR, 49.4), (56.3, 49.4), (56.7, 49.8), (57.75, 49.8)])
T("I2C_SCL", F, [(XR, 49.0), (56.7, 49.0), (57.1, 49.4), (60.2, 49.4)])
T("SPEC_SDB", F, [(XR, 47.8), (57.0554, 47.8)])
T("SPEC_RSET", F, [(55.2, 51.3), (55.2, 52.15)])
# ground pins into the exposed pad (centre 53.4, 48.8; 3.6 x 3.6)
T("GND", F, [pad["4"], (54.0, 47.3)], w=0.2)                      # PGND
T("GND", F, [pad["11"], (51.8, 47.0), (51.95, 47.15)])             # PGND (corner: 0.15 wide)
T("GND", F, [pad["29"], (54.8, 50.4)], w=0.2)                     # AGND
T("GND", F, [pad["36"], (55.0, 48.6)], w=0.2)                     # ADDR = GND -> 0x50
T("GND", F, [pad["39"], (55.0, 47.4)], w=0.2)                     # IICRST low
T("GND", F, [pad["40"], (55.05, 47.0), (54.9, 47.15)])             # GND (corner: 0.15 wide)
print("courtyard overlaps:", bd.overlaps(["U16", "C77"]))
bd.save(DST)
shutil.copy(PRO, DST.replace(".kicad_pcb", ".kicad_pro"))
