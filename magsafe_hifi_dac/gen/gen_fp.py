"""Project footprint: XMOS XU316 QF60 (7x7 mm, 0.4 mm pitch, 4 VDD paddles + GND paddle).
Pad geometry taken from an XMOS-designed XU316 QF60 board; via pattern per the XU316
datasheet (4x4 vias under the GND paddle, 4 vias under each VDD paddle)."""
import os, re
from design2 import PROJECT

LIB = "/home/claude/%s/%s.pretty" % (PROJECT, PROJECT)
os.makedirs(LIB, exist_ok=True)
NAME = "XMOS_QFN-60_7x7mm_P0.4mm_5EP"

def f(v):
    return ("%.4f" % v).rstrip("0").rstrip(".")

lines = []
def add(s):
    lines.append("  " + s)

pads = []
# pins 1-15 left (top->bottom), 16-30 bottom (left->right), 31-45 right (bottom->top), 46-60 top (right->left)
for i in range(15):
    y = -2.8 + i * 0.4
    pads.append((str(1 + i), -3.5, y, 0.8, 0.2))
    pads.append((str(16 + i), -2.8 + i * 0.4, 3.5, 0.2, 0.8))
    pads.append((str(31 + i), 3.5, 2.8 - i * 0.4, 0.8, 0.2))
    pads.append((str(46 + i), 2.8 - i * 0.4, -3.5, 0.2, 0.8))
pads.sort(key=lambda p: int(p[0]))

out = ['(footprint "%s" (version 20221018) (generator pcbnew)' % NAME,
       '  (layer "F.Cu")',
       '  (descr "XMOS XU316-1024-QF60A/B, QFN-60 7x7 mm, 0.4 mm pitch, four VDD paddles (61-64) and a GND paddle (65)")',
       '  (tags "QFN 0.4 XMOS xcore.ai XU316")',
       '  (attr smd)',
       '  (fp_text reference "REF**" (at 0 -5.1) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))',
       '  (fp_text value "%s" (at 0 5.1) (layer "F.Fab") (effects (font (size 0.8 0.8) (thickness 0.12))))' % NAME,
       '  (fp_text user "${REFERENCE}" (at 0 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))']
# fab outline with chamfer
out.append('  (fp_poly (pts (xy -2.5 -3.5) (xy 3.5 -3.5) (xy 3.5 3.5) (xy -3.5 3.5) (xy -3.5 -2.5)) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))')
# silk corner marks
for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
    x0, y0 = 3.61 * sx, 3.61 * sy
    if (sx, sy) != (-1, -1):
        out.append('  (fp_line (start %s %s) (end %s %s) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))' % (f(x0), f(y0), f(x0 - 0.45 * sx), f(y0)))
    out.append('  (fp_line (start %s %s) (end %s %s) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))' % (f(x0), f(y0), f(x0), f(y0 - 0.45 * sy)))
out.append('  (fp_poly (pts (xy -4.1 -3.61) (xy -4.4 -3.85) (xy -4.4 -3.37)) (stroke (width 0.12) (type solid)) (fill solid) (layer "F.SilkS"))')
out.append('  (fp_rect (start -4.15 -4.15) (end 4.15 4.15) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))')
for (num, x, y, w, h) in pads:
    out.append('  (pad "%s" smd roundrect (at %s %s) (size %s %s) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25))'
               % (num, f(x), f(y), f(w), f(h)))
# VDD paddles 61..64: left, bottom, right, top strips
strips = {"61": (-2.5, 0, 0.6, 3.6), "62": (0, 2.5, 3.6, 0.6), "63": (2.5, 0, 0.6, 3.6), "64": (0, -2.5, 3.6, 0.6)}
for num, (x, y, w, h) in strips.items():
    out.append('  (pad "%s" smd rect (at %s %s) (size %s %s) (layers "F.Cu" "F.Mask") (zone_connect 2))'
               % (num, f(x), f(y), f(w), f(h)))
    # paste in two windows per strip
    for k in (-0.9, 0.9):
        px, py = (x, y + k) if w < h else (x + k, y)
        pw, ph = (0.45, 1.3) if w < h else (1.3, 0.45)
        out.append('  (pad "" smd rect (at %s %s) (size %s %s) (layers "F.Paste"))' % (f(px), f(py), f(pw), f(ph)))
    # four vias
    for k in (-1.35, -0.45, 0.45, 1.35):
        vx, vy = (x, y + k) if w < h else (x + k, y)
        out.append('  (pad "%s" thru_hole circle (at %s %s) (size 0.45 0.45) (drill 0.25) (layers "*.Cu") (zone_connect 2))'
                   % (num, f(vx), f(vy)))
# GND paddle
out.append('  (pad "65" smd rect (at 0 0) (size 3.6 3.6) (layers "F.Cu" "F.Mask") (zone_connect 2))')
for i in (-0.9, 0.9):
    for j in (-0.9, 0.9):
        out.append('  (pad "" smd rect (at %s %s) (size 1.4 1.4) (layers "F.Paste"))' % (f(i), f(j)))
for i in range(4):
    for j in range(4):
        out.append('  (pad "65" thru_hole circle (at %s %s) (size 0.6 0.6) (drill 0.3) (layers "*.Cu") (zone_connect 2))'
                   % (f(-1.2 + i * 0.8), f(-1.2 + j * 0.8)))
out.append('  (model "${KIPRJMOD}/%s.3dshapes/XMOS_QFN-60_7x7mm_P0.4mm.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))' % PROJECT)
out.append(')')
open(os.path.join(LIB, NAME + ".kicad_mod"), "w").write("\n".join(out) + "\n")

# The 208-mil SOIC-8 for the flash: KiCad 8+ renamed it in its library and has no 3D model for
# it, so the project keeps its own copy (KiCad 7 library footprint) with a bundled model.
soic = open("/usr/share/kicad/footprints/Package_SO.pretty/SOIC-8_5.23x5.23mm_P1.27mm.kicad_mod").read()
soic = re.sub(r'\(model "?[^"\s]+"?', '(model "${KIPRJMOD}/%s.3dshapes/SOIC-8_5.23x5.23mm_P1.27mm.step"' % PROJECT, soic, count=1)
assert "KIPRJMOD" in soic
open(os.path.join(LIB, "SOIC-8_5.23x5.23mm_P1.27mm.kicad_mod"), "w").write(soic)
open("/home/claude/%s/fp-lib-table" % PROJECT, "w").write(
    '(fp_lib_table\n  (version 7)\n  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.pretty")(options "")(descr "Project footprints"))\n)\n'
    % (PROJECT, PROJECT))
print("footprint written:", len(pads), "pins")

# XUNPU TS-1088(R) 3.9 x 2.9 x 2.5 mm SMD tactile switch. Geometry from KiCad 10's library footprint
# SW_SPST_TS-1088-xR025 (KiCad 7 has none), written in KiCad 7 format; KiCad's 3D model is bundled.
sw = [
    '(footprint "SW_SPST_TS-1088-xR025" (version 20221018) (generator pcbnew)',
    '  (layer "F.Cu")',
    '  (descr "SMD tactile switch 3.9x2.9x2.5 mm, XUNPU TS-1088R-02526 (260 gf) / TS-1088-AR02516 (160 gf). Pads from KiCad 10 SW_SPST_TS-1088-xR025")',
    '  (tags "tactile switch button")',
    '  (attr smd)',
    '  (fp_text reference "REF**" (at 0 -2.65) (layer "F.Fab") (effects (font (size 0.8 0.8) (thickness 0.12))))',
    '  (fp_text value "SW_SPST_TS-1088-xR025" (at 0 2.65) (layer "F.Fab") (effects (font (size 0.8 0.8) (thickness 0.12))))',
]
for a, b in [((-2.1, -1.65), (2.1, -1.65)), ((-2.1, -1.26), (-2.1, -1.65)), ((-2.1, 1.26), (-2.1, 1.65)),
             ((-2.1, 1.65), (2.1, 1.65)), ((2.1, -1.65), (2.1, -1.26)), ((2.1, 1.65), (2.1, 1.26))]:
    sw.append('  (fp_line (start %g %g) (end %g %g) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))' % (a + b))
sw.append('  (fp_rect (start -3 -1.75) (end 3 1.75) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))')
sw.append('  (fp_rect (start -1.95 -1.5) (end 1.95 1.5) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))')
sw.append('  (fp_circle (center 0 0) (end 0.9 0) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))')
for n, x in (("1", -2.225), ("2", 2.225)):
    sw.append('  (pad "%s" smd roundrect (at %g 0) (size 1.05 2) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.2380952381))' % (n, x))
sw.append('  (model "${KIPRJMOD}/%s.3dshapes/SW_SPST_TS-1088-xR025.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))' % PROJECT)
sw.append(")")
open(os.path.join(LIB, "SW_SPST_TS-1088-xR025.kicad_mod"), "w").write("\n".join(sw) + "\n")
