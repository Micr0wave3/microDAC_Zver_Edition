"""STEP models for the parts KiCad's 3D library has no model for.

KiCad model axes: X right, Y = -footprint y (up on the screen), Z up from the board's top surface, mm.
- USB_C_Receptacle_HRO_TYPE-C-31-M-12.step : copied from KiCad's own demo projects
  (kicad-demos, royalblue54L_feather), aligned to the standard footprint with no offset
- Jack_3.5mm_CUI_SJ-3524-SMT_Horizontal.step : drawn from the footprint's fab outline
  (6 x 14.5 mm body, 5 mm nose), 5 mm tall, Ø3.6 mm plug opening, plus the tip-switch (TN) tab
- XMOS_QFN-60_7x7mm_P0.4mm.step : 7 x 7 x 0.85 mm QFN-60 body for the XU316
- SOIC-8_5.23x5.23mm_P1.27mm.step : 208-mil SOIC-8 for the W25Q32JW flash"""
import os, shutil, sys
import cadquery as cq

OUT = sys.argv[1] if len(sys.argv) > 1 else "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.3dshapes"
USB_SRC = sys.argv[2] if len(sys.argv) > 2 else None
os.makedirs(OUT, exist_ok=True)
BLACK = cq.Color(0.10, 0.10, 0.11)
METAL = cq.Color(0.80, 0.80, 0.82)
MARK = cq.Color(0.55, 0.55, 0.55)


def box(x0, x1, y0, y1, z0, z1):
    return cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))


def save(assy, name):
    path = os.path.join(OUT, name)
    assy.save(path, exportType="STEP")
    print("wrote", path)


# ---------------------------------------------------------------- 3.5 mm jacks (CUI SJ-3523-SMT / SJ-3524-SMT)
def jack(with_tn):
    H, ZC = 5.0, 2.5                                   # body height, plug axis height
    body = box(-3, 3, -8.5, 6, 0, H)
    nose = cq.Workplane("XZ", origin=(0, 8.5, 0)).center(0, ZC).circle(2.5).extrude(2.5)   # Y 6 .. 8.5
    shell = body.union(nose)
    bore = cq.Workplane("XZ", origin=(0, 8.6, 0)).center(0, ZC).circle(1.8).extrude(13.6)  # Y -5 .. 8.6
    shell = shell.cut(bore)
    pins = None
    for (px, py) in [(3.7, 1.6), (-3.7, 3.6), (-3.7, -5.8)]:          # R, S, T pads (Y already flipped)
        s = 1 if px > 0 else -1
        foot = box(min(s * 3.0, s * 4.8), max(s * 3.0, s * 4.8), py - 0.6, py + 0.6, 0, 0.2)
        wall = box(min(s * 3.0, s * 3.2), max(s * 3.0, s * 3.2), py - 0.6, py + 0.6, 0, 2.6)
        t = foot.union(wall)
        pins = t if pins is None else pins.union(t)
    if with_tn:                                        # tip switch: tab out of the back face (pad 0.75, 9.8)
        t = box(0.15, 1.35, -10.8, -8.5, 0, 0.2).union(box(0.15, 1.35, -8.7, -8.5, 0, 2.6))
        pins = pins.union(t)
    pegs = None
    for py in (-4.5, 2.5):                                             # locating pegs into the Ø1.7 holes
        p = cq.Workplane("XY", origin=(0, py, -1.0)).circle(0.75).extrude(1.0)
        pegs = p if pegs is None else pegs.union(p)
    name = "SJ-3524-SMT" if with_tn else "SJ-3523-SMT"
    a = cq.Assembly(name=name)
    a.add(shell.union(pegs), name="body", color=BLACK)
    a.add(pins, name="terminals", color=METAL)
    save(a, "Jack_3.5mm_CUI_%s_Horizontal.step" % name)


jack(True)          # rev 2.4 uses the SJ-3524 (tip switch for plug detect); jack(False) draws the SJ-3523

# ---------------------------------------------------------------- QFN-60 7 x 7 mm (XU316)
q = box(-3.5, 3.5, -3.5, 3.5, 0, 0.85)
leads = None
for i in range(15):
    c = -2.8 + 0.4 * i
    for l in (box(-3.52, -3.1, c - 0.1, c + 0.1, 0, 0.2), box(3.1, 3.52, c - 0.1, c + 0.1, 0, 0.2),
              box(c - 0.1, c + 0.1, -3.52, -3.1, 0, 0.2), box(c - 0.1, c + 0.1, 3.1, 3.52, 0, 0.2)):
        leads = l if leads is None else leads.union(l)
dot = cq.Workplane("XY", origin=(-2.7, 2.7, 0.85)).circle(0.3).extrude(0.01)   # pin 1: top-left
a = cq.Assembly(name="XU316_QFN60")
a.add(q, name="body", color=BLACK)
a.add(leads, name="terminals", color=METAL)
a.add(dot, name="pin1", color=MARK)
save(a, "XMOS_QFN-60_7x7mm_P0.4mm.step")

# ---------------------------------------------------------------- SOIC-8 208 mil (W25Q32JW)
s_body = box(-2.615, 2.615, -2.615, 2.615, 0.1, 1.9)
leads = None
for y in (1.905, 0.635, -0.635, -1.905):
    for s in (-1, 1):
        arm = box(min(s * 2.615, s * 3.15), max(s * 2.615, s * 3.15), y - 0.21, y + 0.21, 0.85, 1.05)
        leg = box(min(s * 2.95, s * 3.15), max(s * 2.95, s * 3.15), y - 0.21, y + 0.21, 0, 1.05)
        foot = box(min(s * 2.95, s * 4.0), max(s * 2.95, s * 4.0), y - 0.21, y + 0.21, 0, 0.2)
        l = arm.union(leg).union(foot)
        leads = l if leads is None else leads.union(l)
dot = cq.Workplane("XY", origin=(-1.8, 1.8, 1.9)).circle(0.35).extrude(0.01)    # pin 1: top-left
a = cq.Assembly(name="SOIC8_208mil")
a.add(s_body, name="body", color=BLACK)
a.add(leads, name="leads", color=METAL)
a.add(dot, name="pin1", color=MARK)
save(a, "SOIC-8_5.23x5.23mm_P1.27mm.step")

# ---------------------------------------------------------------- USB-C (KiCad demo model)
if USB_SRC:
    shutil.copy(USB_SRC, os.path.join(OUT, "USB_C_Receptacle_HRO_TYPE-C-31-M-12.step"))
    print("copied USB-C model")
