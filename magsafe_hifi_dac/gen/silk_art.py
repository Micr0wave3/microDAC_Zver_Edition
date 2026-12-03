"""Turn a picture into dithered silkscreen artwork for one whole side of the board.

python3 silk_art.py IMAGE NAME [back|front]

- Atkinson dither on a 0.25 mm grid (256 x 380 dots over 64 x 95 mm): JLCPCB prints
  0.25 mm silkscreen dots reliably; finer dots break up.
- Ink goes where the picture is light: white silkscreen on dark (ideally black) solder mask
  looks like the original.
- Kept 0.3 mm inside the board outline (plug notch included) and 0.3 mm clear of every
  opening in the solder mask on that side (mounting holes, connector legs). Tented vias are
  fine to print over.
Writes into <project>/art/: NAME.svg and NAME.png (as seen when looking at that side),
plus a footprint <project>.pretty/Art_NAME_<Side>.kicad_mod whose anchor is the board
centre, with the artwork already on that side's silkscreen (mirrored for the back)."""
import os, sys, uuid
import numpy as np
from PIL import Image, ImageOps, ImageFilter
from shapely.geometry import Point, box
from shapely.ops import unary_union
from shapely.prepared import prep
import pcbnew
from pcblib import OX, OY, BW, BH, board_polygon
from design2 import PROJECT

IMG, NAME = sys.argv[1], sys.argv[2]
SIDE = sys.argv[3] if len(sys.argv) > 3 else "back"
P = 0.25
W, H = round(BW / P), round(BH / P)
PRJ = "/home/claude/" + PROJECT
ART = os.path.join(PRJ, "art")
os.makedirs(ART, exist_ok=True)
LAYER = "B.SilkS" if SIDE == "back" else "F.SilkS"

# ------------------------------------------------------------- picture -> dots
g = Image.open(IMG).convert("L").resize((W, H), Image.LANCZOS)
g = g.filter(ImageFilter.UnsharpMask(radius=1.2, percent=80, threshold=2))
g = ImageOps.autocontrast(g, cutoff=0.5)
a = np.asarray(g, dtype=float) / 255.0
dots = np.zeros((H, W), dtype=bool)
for y in range(H):
    for x in range(W):
        o = a[y, x]; n = 1.0 if o >= 0.5 else 0.0; dots[y, x] = bool(n); e = (o - n) / 8
        for dx, dy in ((1, 0), (2, 0), (-1, 1), (0, 1), (1, 1), (0, 2)):
            xx, yy = x + dx, y + dy
            if 0 <= xx < W and yy < H:
                a[yy, xx] += e

# ------------------------------------------------------------- where ink may go (board top view)
b = pcbnew.LoadBoard(os.path.join(PRJ, PROJECT + ".kicad_pcb"))
mask_layer = pcbnew.B_Mask if SIDE == "back" else pcbnew.F_Mask
holes = []
for fp in b.GetFootprints():
    for pad in fp.Pads():
        pos = pad.GetPosition()
        c = (pcbnew.ToMM(pos.x) - OX, pcbnew.ToMM(pos.y) - OY)
        if pad.IsOnLayer(mask_layer) or pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
            r = max(pcbnew.ToMM(pad.GetSize().x), pcbnew.ToMM(pad.GetSize().y),
                    pcbnew.ToMM(pad.GetDrillSize().x), pcbnew.ToMM(pad.GetDrillSize().y)) / 2
            holes.append(Point(c).buffer(r + 0.3))
allowed = prep(board_polygon(0.3).difference(unary_union(holes)))


def top_x(xv):                      # view x (looking at the printed side) -> board top-view x
    return BW - xv if SIDE == "back" else xv


for y in range(H):
    for x in range(W):
        if dots[y, x]:
            x0, x1 = sorted((top_x(x * P), top_x((x + 1) * P)))
            if not allowed.contains(box(x0, y * P, x1, (y + 1) * P)):
                dots[y, x] = False

# ------------------------------------------------------------- dots -> rectangles (view coords)
runs = {}
for y in range(H):
    x = 0
    while x < W:
        if dots[y, x]:
            s = x
            while x < W and dots[y, x]:
                x += 1
            runs.setdefault(y, []).append((s, x))
        else:
            x += 1
rects, open_ = [], {}
for y in range(H + 1):
    cur = set(runs.get(y, []))
    for k in list(open_):
        if k not in cur:
            y0 = open_.pop(k); rects.append((k[0], y0, k[1], y))
    for k in cur:
        open_.setdefault(k, y)

# ------------------------------------------------------------- SVG + PNG (as seen from that side)
svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="%gmm" height="%gmm" viewBox="0 0 %g %g">' % (BW, BH, BW, BH),
       '<g fill="#000000" stroke="none">']
svg += ['<rect x="%g" y="%g" width="%g" height="%g"/>' % (x0 * P, y0 * P, (x1 - x0) * P, (y1 - y0) * P)
        for x0, y0, x1, y1 in rects]
svg += ["</g>", "</svg>"]
open(os.path.join(ART, NAME + ".svg"), "w").write("\n".join(svg) + "\n")
Image.fromarray(np.where(dots, 0, 255).astype(np.uint8)).convert("1").save(
    os.path.join(ART, NAME + ".png"), dpi=(25.4 / P, 25.4 / P))

# ------------------------------------------------------------- KiCad footprint (anchor = board centre)
cx, cy = BW / 2, BH / 2
fpname = "Art_%s_%s" % (NAME, SIDE.capitalize())
out = ['(footprint "%s" (version 20221018) (generator pcbnew)' % fpname,
       '  (layer "F.Cu")',
       '  (descr "Dithered silkscreen artwork for the %s of the board, 64 x 95 mm. Place with the anchor at the board centre (%g, %g mm in KiCad coordinates)")' % (SIDE, OX + cx, OY + cy),
       '  (attr board_only exclude_from_pos_files exclude_from_bom)',
       '  (fp_text reference "ART1" (at 0 0) (layer "F.Fab") hide (effects (font (size 1 1) (thickness 0.15))))',
       '  (fp_text value "%s" (at 0 2) (layer "F.Fab") hide (effects (font (size 1 1) (thickness 0.15))))' % NAME]
for x0, y0, x1, y1 in rects:
    xa, xb = sorted((top_x(x0 * P) - cx, top_x(x1 * P) - cx))
    ya, yb = y0 * P - cy, y1 * P - cy
    out.append('  (fp_poly (pts (xy %.4f %.4f) (xy %.4f %.4f) (xy %.4f %.4f) (xy %.4f %.4f)) '
               '(stroke (width 0) (type solid)) (fill solid) (layer "%s") (tstamp %s))'
               % (xa, ya, xb, ya, xb, yb, xa, yb, LAYER, uuid.uuid5(uuid.NAMESPACE_URL, "%s/%d/%d/%d" % (NAME, x0, y0, x1))))
out.append(")")
lib = os.path.join(PRJ, PROJECT + ".pretty")
open(os.path.join(lib, fpname + ".kicad_mod"), "w").write("\n".join(out) + "\n")
print("%s: %d dots, %d rectangles, ink coverage %.1f %% -> %s.kicad_mod, art/%s.svg/.png"
      % (SIDE, dots.sum(), len(rects), 100 * dots.mean(), fpname, NAME))
