"""Rev 3.0 project footprints.

USB_C_Receptacle_Amphenol_124019772112A: the KiCad 10 library footprint of Amphenol's IPX8 (IP68 with
its panel gasket) USB 2.0 Type-C receptacle, rewritten in the KiCad 7 file format so both KiCad
versions used here read it. Changes from the library copy:
  * the shield pads are named S1, the symbol's shield pin (library: SH)
  * the pad at +3.55 mm in the A row is named A12 (library: a second A1); both are GND
  * the shield slots are 0.50 x 1.50 / 0.50 x 1.70 mm (library 0.45 wide), JLCPCB's narrowest
    plated slot; the pads stay 0.95 mm wide
The footprint's Dwgs.User line at y = +1.575 is the board edge: the sealing nose (with its O-ring
groove) sticks 2.75 mm out past the edge into the case wall.
"""
import re, sys

SRC = "/opt/k10/usr/share/kicad/footprints/Connector_USB.pretty/USB_C_Receptacle_Amphenol_124019772112A.kicad_mod"
LIB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.pretty/"
NAME = "USB_C_Receptacle_Amphenol_124019772112A"

s = open(SRC).read()

def fnum(v):
    return ("%.4f" % float(v)).rstrip("0").rstrip(".")

out = ['(footprint "%s" (version 20221018) (generator pcbnew)' % NAME,
       '  (layer "F.Cu")',
       '  (descr "Amphenol 124019772112A USB 2.0 Type-C receptacle, IPX8 waterproof with panel gasket, dual-row SMT + 4 shield tabs. '
       'Board edge at y = +1.575 (nose sticks 2.75 mm out). From KiCad 10 Connector_USB, KiCad 7 format, 0.5 mm shield slots. '
       'https://cdn.amphenol-cs.com/media/wysiwyg/files/drawing/c12401977-3.pdf")',
       '  (tags "USB C Type-C waterproof IPX8 Amphenol")',
       '  (attr smd)',
       '  (fp_text reference "REF**" (at 0 -5.6) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))',
       '  (fp_text value "%s" (at 0 5.6) (layer "F.Fab") (effects (font (size 0.8 0.8) (thickness 0.12))))' % NAME]

# graphics
for m in re.finditer(r'\((fp_line|fp_rect|fp_arc)\s+(.*?)\(layer "([^"]+)"\)', s, re.S):
    kind, body, layer = m.groups()
    pts = dict((k, (fnum(x), fnum(y))) for k, x, y in re.findall(r'\((start|end|mid)\s+([-\d.]+)\s+([-\d.]+)\)', body))
    w = re.search(r'\(width ([\d.]+)\)', body)
    w = w.group(1) if w else "0.1"
    if layer == "Cmts.User":
        continue
    geo = " ".join("(%s %s %s)" % (k, pts[k][0], pts[k][1]) for k in ("start", "mid", "end") if k in pts)
    fill = " (fill none)" if kind == "fp_rect" else ""
    out.append('  (%s %s (stroke (width %s) (type solid))%s (layer "%s"))' % (kind, geo, w, fill, layer))
out.append('  (fp_text user "PCB EDGE" (at 0 2.2) (layer "Dwgs.User") (effects (font (size 0.5 0.5) (thickness 0.08))))')

seen_a1 = 0
for m in re.finditer(r'\(pad "([^"]*)" (smd|thru_hole) (\w+)\s+\(at ([-\d.]+) ([-\d.]+)\)\s+\(size ([\d.]+) ([\d.]+)\)(.*?)\n\t\)', s, re.S):
    name, kind, shape, x, y, sx, sy, rest = m.groups()
    if name == "A1" and float(x) > 0:
        name = "A12"
    if name == "SH":
        name = "S1"
    if kind == "smd":
        rr = re.search(r'\(roundrect_rratio ([\d.]+)\)', rest)
        out.append('  (pad "%s" smd roundrect (at %s %s) (size %s %s) (layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio %s))'
                   % (name, fnum(x), fnum(y), sx, sy, rr.group(1) if rr else "0.25"))
    else:
        dl = re.search(r'\(drill oval ([\d.]+) ([\d.]+)\)', rest)
        dx, dy = float(dl.group(1)), float(dl.group(2))
        dx2, dy2 = 0.5, dy + 0.05
        out.append('  (pad "%s" thru_hole oval (at %s %s) (size %s %s) (drill oval %s %s) (layers "*.Cu" "*.Mask"))'
                   % (name, fnum(x), fnum(y), sx, sy, fnum(dx2), fnum(dy2)))
out.append('  (model "${KIPRJMOD}/magsafe_hifi_dac.3dshapes/%s.step" (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))' % NAME)
out.append(')')
open(LIB + NAME + ".kicad_mod", "w").write("\n".join(out) + "\n")
print("wrote", NAME, sum(1 for l in out if "(pad " in l), "pads")
