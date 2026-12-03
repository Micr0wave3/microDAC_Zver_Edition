"""Exact-scale pictures of both board sides to draw artwork on.

python3 art_canvas.py TOP_RENDER.png BOTTOM_RENDER.png OUTDIR

Takes two straight-on KiCad 3D renders (kicad-cli pcb render --side top/bottom, transparent
background), finds the four mounting holes in each, and resamples them so the picture covers
exactly the 64 x 95 mm board outline box at PXMM pixels per mm, each side shown as you see it
when you look at that side (the back is mirrored left-right compared with the top view).
silk_art.py reads drawings in this same frame, so a drawing made on these comes straight back.

Also writes a transparent overlay per side, same size:
  red    silkscreen will not print here (pad and mask openings, holes, 0.3 mm board edge band)
  amber  front only: under a part, so silk there would be hidden"""
import os, sys, math
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage
from shapely.geometry import Point, MultiPoint, Polygon
from shapely.ops import unary_union
import pcbnew
from pcblib import OX, OY, BW, BH, board_polygon
from design2 import PROJECT

PXMM = 40
TOP, BOT, OUT = sys.argv[1:4]
os.makedirs(OUT, exist_ok=True)
PCB = "/home/claude/%s/%s.kicad_pcb" % (PROJECT, PROJECT)
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM
def bxy(v):
    return (L(v.x) - OX, L(v.y) - OY)

HOLES = [bxy(b.FindFootprintByReference(r).GetPosition()) for r in ("H1", "H2", "H3", "H4")]
CW, CH = round(BW * PXMM), round(BH * PXMM)


def fit(path, mirror):
    """Return (image, s, a, c): render pixel u = a + s*xv, v = c + s*y, xv = view x in mm."""
    im = Image.open(path).convert("RGBA")
    arr = np.asarray(im).copy()
    # the high-quality renderer leaves a faint shadow halo (alpha < 200) around and inside the
    # board's openings: treat it as background
    arr[:, :, 3] = np.where(arr[:, :, 3] >= 200, 255, 0)
    im = Image.fromarray(arr, "RGBA")
    al = arr[:, :, 3]
    ys, xs = np.nonzero(al > 20)
    u0, u1, v0 = xs.min(), xs.max(), ys.min()
    s0 = (u1 - u0) / BW                       # nothing sticks out sideways
    lab, n = ndimage.label(al < 20)
    edge = set(np.unique(np.concatenate([lab[0], lab[-1], lab[:, 0], lab[:, -1]])))
    blobs = []
    for k in range(1, n + 1):
        if k in edge:
            continue
        yy, xx = np.nonzero(lab == k)
        if len(xx) > 0.5 * math.pi * (1.1 * s0) ** 2:      # at least half a 2.2 mm hole
            blobs.append((xx.mean(), yy.mean()))
    pts_v, pts_i = [], []
    for (x, y) in HOLES:
        xv = BW - x if mirror else x
        pu, pv = u0 + s0 * xv, v0 + s0 * y
        best = min(blobs, key=lambda q: math.hypot(q[0] - pu, q[1] - pv))
        assert math.hypot(best[0] - pu, best[1] - pv) < 3 * s0, (path, x, y, best, (pu, pv))
        pts_v.append((xv, y)); pts_i.append(best)
    # least squares for u = a + s*xv, v = c + s*y
    A, rhs = [], []
    for (xv, y), (u, v) in zip(pts_v, pts_i):
        A.append([xv, 1, 0]); rhs.append(u)
        A.append([y, 0, 1]); rhs.append(v)
    (s, a, c), res, *_ = np.linalg.lstsq(np.array(A), np.array(rhs), rcond=None)
    err = max(math.hypot(a + s * xv - u, c + s * y - v) for (xv, y), (u, v) in zip(pts_v, pts_i))
    print("%s: %.2f px/mm in the render, hole fit error %.2f px (%.3f mm)" % (os.path.basename(path), s, err, err / s))
    return im, s, a, c


def canvas(path, mirror, name):
    im, s, a, c = fit(path, mirror)
    k = s / PXMM
    out = im.transform((CW, CH), Image.AFFINE, (k, 0, a + 0.5 * k - 0.5, 0, k, c + 0.5 * k - 0.5), resample=Image.BICUBIC)
    # KiCad draws "black" solder mask as a translucent coat, so it comes out brown over the
    # copper. Real black mask is a near-neutral matte black: take the colour out of the dark tones.
    rgb = np.asarray(out).astype(float)
    hsv = np.asarray(out.convert("RGB").convert("HSV")).astype(float)
    dark = hsv[:, :, 2] < 95
    grey = rgb[:, :, :3].mean(axis=2, keepdims=True)
    rgb[:, :, :3] = np.where(dark[:, :, None], grey * 0.72, rgb[:, :, :3])
    out = Image.fromarray(rgb.clip(0, 255).astype(np.uint8), "RGBA")
    # keep the rendered see-through parts (holes, notch) see-through; drop anything past the box
    out.save(os.path.join(OUT, name))
    return out


def rasterize(geom, mirror):
    m = Image.new("L", (CW, CH), 0)
    d = ImageDraw.Draw(m)
    polys = [geom] if geom.geom_type == "Polygon" else list(getattr(geom, "geoms", []))
    def px(ring):
        return [(((BW - x) if mirror else x) * PXMM, y * PXMM) for x, y in ring.coords]
    acc = np.zeros((CH, CW), dtype=bool)
    for p in polys:
        if p.is_empty or p.geom_type != "Polygon":
            continue
        t = Image.new("L", (CW, CH), 0); td = ImageDraw.Draw(t)
        td.polygon(px(p.exterior), fill=255)
        for r in p.interiors:
            td.polygon(px(r), fill=0)
        acc |= np.asarray(t) > 0
    return acc


def keepout(side):
    mask_layer = pcbnew.F_Mask if side == "top" else pcbnew.B_Mask
    no_print = [board_polygon(0).difference(board_polygon(0.3))]
    hidden = []
    for fp in b.GetFootprints():
        for pad in fp.Pads():
            c = Point(bxy(pad.GetPosition()))
            if pad.GetDrillSize().x > 0:
                no_print.append(c.buffer(max(L(pad.GetDrillSize().x), L(pad.GetDrillSize().y)) / 2 + 0.3))
            if pad.IsOnLayer(mask_layer):
                sh = pad.GetEffectivePolygon()
                for i in range(sh.OutlineCount()):
                    o = sh.Outline(i)
                    pts = [bxy(o.CPoint(j)) for j in range(o.PointCount())]
                    if len(pts) >= 3:
                        no_print.append(Polygon(pts).buffer(0.1))
        if side == "top" and fp.GetLayer() == pcbnew.F_Cu and not fp.GetReference().startswith("H"):
            pts = []
            for it in fp.GraphicalItems():
                if it.GetLayer() == pcbnew.F_CrtYd and it.GetClass() in ("FP_SHAPE", "PCB_SHAPE", "MGRAPHIC"):
                    a, e = bxy(it.GetStart()), bxy(it.GetEnd())
                    if it.GetShape() == pcbnew.SHAPE_T_CIRCLE:
                        r = math.dist(a, e); pts += [(a[0] - r, a[1] - r), (a[0] + r, a[1] + r)]
                    else:
                        pts += [a, e, (a[0], e[1]), (e[0], a[1])]
            if len(pts) >= 3:
                hidden.append(MultiPoint(pts).convex_hull)
    inside = board_polygon(0)
    red = unary_union(no_print).intersection(inside)
    amber = unary_union(hidden).intersection(inside).difference(red) if hidden else None
    return red, amber


def overlay(side, mirror, name):
    red, amber = keepout(side)
    rgba = np.zeros((CH, CW, 4), dtype=np.uint8)
    if amber is not None:
        am = rasterize(amber, mirror)
        rgba[am] = (255, 170, 0, 120)
    rm = rasterize(red, mirror)
    rgba[rm] = (235, 40, 40, 150)
    Image.fromarray(rgba, "RGBA").save(os.path.join(OUT, name))
    print("%s: no-print %.0f mm2%s" % (name, red.area, "" if amber is None else ", under parts %.0f mm2" % amber.area))


canvas(TOP, False, PROJECT + "_front_%dpxmm.png" % PXMM)
canvas(BOT, True, PROJECT + "_back_%dpxmm.png" % PXMM)
overlay("top", False, PROJECT + "_front_no_print_overlay.png")
overlay("bottom", True, PROJECT + "_back_no_print_overlay.png")
print("canvas %d x %d px = %g x %g mm" % (CW, CH, BW, BH))
