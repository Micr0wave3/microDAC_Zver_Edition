"""Exposed-gold (ENIG) waveform for the empty band at the top of the front side.

A sine that starts as a coarse sample-and-hold staircase (few levels, long steps) on the left
and gets finer until it is a smooth wave on the right: bits in, sound out.

Gold artwork = copper with the solder mask opened over it. The copper is drawn 0.1 mm wider
than the mask opening, so small misregistration between the two only ever shows gold.
No solder paste. The copper has no net, so the ground pour keeps its clearance around it;
GND stitching vias under the lines must be deleted (the script lists them).

Writes <project>.pretty/Art_Gold_Waveform.kicad_mod (anchor = art centre),
art/gold_waveform.svg (the exposed gold, true size) and art/gold_waveform.png (preview)."""
import math, os, uuid
import numpy as np
from shapely.geometry import LineString, Point, box
from shapely.ops import unary_union
import pcbnew
from pcblib import OX, OY
from design2 import PROJECT

PRJ = "/home/claude/" + PROJECT
X0, X1 = 4.0, 60.0                 # art extent, board mm
YC, A = 22.0, 4.6                  # centre line and amplitude (band 16 .. 28 mm)
W = 0.5                            # exposed line width
CU_GROW, CLEAR = 0.1, 0.2          # copper beyond the mask opening; pour clearance
CYCLES = 2.75                      # sine cycles across the art
SPLIT = (1.5 * math.pi + 2 * math.pi + 0.15) / (2 * math.pi * CYCLES)   # staircase ends exactly at a trough
L = X1 - X0


def wave(x):
    return math.sin(2 * math.pi * CYCLES * (x - X0) / L - 0.15)


def quant(v, n):
    lv = np.linspace(-1, 1, n)
    return float(lv[np.argmin(abs(lv - v))])


# staircase: sample period 3.4 mm -> 0.75 mm, levels 3 -> 17
pts, x = [], X0
xs = X0 + SPLIT * L
while x < xs - 1e-6:
    u = (x - X0) / (xs - X0)
    ps = 3.4 * (1 - u) + 0.6 * u
    n = int(round(3 + 14 * u ** 1.4)) | 1
    q = quant(wave(x), n)
    nx = min(x + ps, xs)
    y = YC - A * q
    if pts:
        pts.append((x, y))
    else:
        pts.append((x, y))
    pts.append((nx, y))
    x = nx
stairs = LineString(pts)
# smooth part, starting where the staircase ends (vertical join to the true curve)
sm = [(xs, pts[-1][1])] + [(xx, YC - A * wave(xx)) for xx in np.linspace(xs, X1, 400)]
smooth = LineString(sm)
art = unary_union([stairs.buffer(W / 2, cap_style=2, join_style=2, mitre_limit=2.0),
                   smooth.buffer(W / 2, cap_style=1, join_style=1)])
art = art.simplify(0.005)
copper = art.buffer(CU_GROW, join_style=2, mitre_limit=2.0)
assert art.geom_type == "Polygon" and not art.interiors, art.geom_type

# silkscreen labels in the empty corners, in the board's ./ style
def text_box(x, y, s, h=1.0):
    return box(x, y - h / 2, x + 0.72 * h * len(s), y + h / 2)

labels = []
for s, cands in (("./bits", [(X0, 16.6), (X0, 27.4)]), ("./sound", [(X1 - 5.2, 27.4), (X1 - 5.2, 16.6)])):
    for (lx, ly) in cands:
        if not text_box(lx, ly, s).buffer(0.35).intersects(copper):
            labels.append((s, lx, ly)); break
print("labels:", labels)

# vias that have to go
b = pcbnew.LoadBoard(os.path.join(PRJ, PROJECT + ".kicad_pcb"))
hit = []
for v in b.GetTracks():
    if v.GetClass() == "PCB_VIA":
        p = Point(pcbnew.ToMM(v.GetPosition().x) - OX, pcbnew.ToMM(v.GetPosition().y) - OY)
        if p.buffer(pcbnew.ToMM(v.GetWidth()) / 2 + CLEAR).intersects(copper):
            hit.append((round(p.x, 2), round(p.y, 2), v.GetNetname()))
print("vias under the art (delete):", len(hit), "all GND" if all(h[2] == "GND" for h in hit) else hit)
# nothing else on F.Cu may be in the way
blk = []
for t in b.GetTracks():
    if t.GetClass() == "PCB_TRACK" and t.GetLayer() == pcbnew.F_Cu:
        seg = LineString([(pcbnew.ToMM(t.GetStart().x) - OX, pcbnew.ToMM(t.GetStart().y) - OY),
                          (pcbnew.ToMM(t.GetEnd().x) - OX, pcbnew.ToMM(t.GetEnd().y) - OY)])
        if seg.buffer(pcbnew.ToMM(t.GetWidth()) / 2 + CLEAR).intersects(copper):
            blk.append(t.GetNetname())
assert not blk, blk

# ---------------------------------------------------------------- footprint
cx, cy = (X0 + X1) / 2, YC
def ring(poly):
    return " ".join("(xy %.4f %.4f)" % (x - cx, y - cy) for x, y in list(poly.exterior.coords)[:-1])

tid = lambda k: uuid.uuid5(uuid.NAMESPACE_URL, "gold-waveform/" + k)
out = ['(footprint "Art_Gold_Waveform" (version 20221018) (generator pcbnew)',
       '  (layer "F.Cu")',
       '  (descr "Exposed-gold waveform artwork, %g x %g mm: copper + solder-mask opening, no paste. Anchor = art centre, at board (%g, %g) mm = KiCad (%g, %g) mm. Delete the GND stitching vias under the lines.")'
       % (round(X1 - X0, 1), round(2 * A + W, 1), cx, cy, OX + cx, OY + cy),
       '  (attr board_only exclude_from_pos_files exclude_from_bom)',
       '  (fp_text reference "ART2" (at 0 0) (layer "F.Fab") hide (effects (font (size 1 1) (thickness 0.15))) (tstamp %s))' % tid("ref"),
       '  (fp_text value "Gold waveform" (at 0 1.5) (layer "F.Fab") hide (effects (font (size 1 1) (thickness 0.15))) (tstamp %s))' % tid("val")]
for s, lx, ly in labels:
    out.append('  (fp_text user "%s" (at %.3f %.3f) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15)) (justify left)) (tstamp %s))'
               % (s, lx - cx, ly - cy, tid(s)))
out.append('  (fp_poly (pts %s) (stroke (width 0) (type solid)) (fill solid) (layer "F.Cu") (tstamp %s))' % (ring(copper), tid("cu")))
out.append('  (fp_poly (pts %s) (stroke (width 0) (type solid)) (fill solid) (layer "F.Mask") (tstamp %s))' % (ring(art), tid("mask")))
out.append(")")
open(os.path.join(PRJ, PROJECT + ".pretty", "Art_Gold_Waveform.kicad_mod"), "w").write("\n".join(out) + "\n")

# ---------------------------------------------------------------- SVG + preview PNG
os.makedirs(os.path.join(PRJ, "art"), exist_ok=True)
def svgpath(poly, ox, oy):
    c = list(poly.exterior.coords)
    return "M" + " L".join("%.3f %.3f" % (x - ox, y - oy) for x, y in c) + " Z"
bx0, by0, bx1, by1 = copper.bounds
pad = 1.0
vw, vh = bx1 - bx0 + 2 * pad, by1 - by0 + 2 * pad
open(os.path.join(PRJ, "art", "gold_waveform.svg"), "w").write(
    '<svg xmlns="http://www.w3.org/2000/svg" width="%.2fmm" height="%.2fmm" viewBox="0 0 %.3f %.3f">\n'
    '<path fill="#000000" d="%s"/>\n</svg>\n' % (vw, vh, vw, vh, svgpath(art, bx0 - pad, by0 - pad)))

from PIL import Image, ImageDraw, ImageFilter
S = 40                                      # px per mm
img = Image.new("RGB", (int(vw * S), int(vh * S)), (16, 18, 17))
m = Image.new("L", img.size, 0); d = ImageDraw.Draw(m)
d.polygon([((x - bx0 + pad) * S, (y - by0 + pad) * S) for x, y in art.exterior.coords], fill=255)
grad = Image.linear_gradient("L").rotate(90).resize(img.size)
gold = Image.merge("RGB", [g.point(lambda v, a=a, b_=b_: int(a + (b_ - a) * v / 255)) for g, (a, b_) in
                           zip([grad] * 3, [(176, 238), (134, 196), (58, 110)])])
glow = m.filter(ImageFilter.GaussianBlur(6)).point(lambda v: v // 3)
img.paste((120, 95, 40), mask=glow)
img.paste(gold, mask=m)
img.save(os.path.join(PRJ, "art", "gold_waveform.png"))
print("art %.1f x %.1f mm | exposed gold %.1f mm2 | footprint anchor at KiCad (%g, %g)"
      % (bx1 - bx0, by1 - by0, art.area, OX + cx, OY + cy))
np.save("/tmp/gold_art_hits.npy", np.array([(h[0], h[1]) for h in hit]))
