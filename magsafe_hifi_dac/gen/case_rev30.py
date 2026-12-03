"""Rev 3.0 case: slim 6061 aluminium tray + lid, one-piece TPU keypad, clear PC windows, TPU jack
seal, a board lock strip. CadQuery; writes STEP (all parts), STL (printed parts) and an assembly.

Frame: X = board x, Y = -board y (KiCad's y points down), Z = 0 on the board's top face. The board
outline, the parts' heights and the connector geometry come from the rev 3.0 layout:
  - J1 / J4 Amphenol 124019772112A (IPX8): their rubber seal flange (9.85 x 3.6, 1.6 deep) sits past
    the board edge and is pressed 0.2 mm against the inside of the bottom wall; the metal nose goes
    through the wall and ends flush with the outside
  - J2 PJ-31060-I: its 5 mm barrel goes through the notch wall, a TPU lip seal hugs the barrel and
    wipes the plug's sleeve (splash-proof with a plug in; a plain jack can't be submersible)
  - the board slides 2.6 mm towards the ports to engage them (the noses can't drop in from above),
    the lock strip then fills the gap at the top edge and keeps it there
  - lid bosses press the board onto the tray floor at the four M2 holes; M2 x 10 countersunk screws
    from the lid into blind threads in the floor, so the phone side stays closed and flat
  - lid seal: 1.0 mm silicone (or TPU 85A) cord in a groove in the lid, over the tray's rim
  - keypad: TPU 95A; caps through the lid, a web clamped in a pocket under the lid, and a skirt that
    stands on the board around the five keys (KSC7, IP67 themselves): the user's "sealed against the
    case and the board"
  - windows: 0.75 mm polycarbonate, bonded into pockets under the lid: the spectrum display + its
    driver, the XMOS, and the status LED
  - phone side: flush recess for a MagSafe magnet ring (54 / 46 mm, 0.7 mm), centred on the ring
    drawn on the board's back silkscreen
python3 case_rev30.py [--check]   (--check: interference check against the board's STEP)"""
import math, os, sys, json
import cadquery as cq

OUT = "/home/claude/magsafe_hifi_dac/case"
BOARD_STEP = "/opt/k10/root/e/board30.step"
HEIGHTS = "/home/claude/magsafe_hifi_dac/gen/heights_rev30.json"

# ---------------------------------------------------------------- parameters (mm)
PCB_T = 1.6
SLIDE = 2.6             # board slide towards the ports during assembly
CLR = 0.3               # board edge to cavity wall
WALL = 2.0
FLOOR = 1.4             # under the board
LID_T = 1.5
Z_LID = 5.7             # lid underside above the board top (jack is 5.0)
BOT_EXTRA = 0.45        # bottom wall is thicker: the receptacle noses end flush outside
MAG_OD, MAG_ID, MAG_T, MAG_C = 54.4, 45.6, 0.7, (32.0, 35.0)
GROOVE_W, GROOVE_D, GROOVE_IN = 1.1, 0.75, 0.45
HOLES = {"H1": (4.5, 4.5), "H2": (59.5, 4.5), "H3": (14.6, 80.4), "H4": (59.5, 90.5)}
BOSS_D, SCREW_CLR, TAP_D, TAP_DEPTH = 4.4, 2.3, 1.6, 1.2
CSK_D = 4.0             # M2 countersunk (DIN 965) head
USB = {"J4": 18.0, "J1": 32.0}
USB_EDGE = 95.0         # board edge line of the receptacles
FLANGE_W, FLANGE_H, FLANGE_Z0, FLANGE_D, FLANGE_SQUEEZE = 9.85, 3.6, -0.25, 1.6, 0.2
NOSE_W, NOSE_H, NOSE_ZC = 8.94, 3.26, 1.5
JACK = (6.0, 2.5)       # barrel axis x, z
JACK_BARREL_D, JACK_FRONT = 5.0, 59.0
LIP_T, LIP_HOLE, GROMMET_D, GROMMET_L = 0.3, 3.2, 7.0, 0.8
GROMMET_ZMAX = 5.25     # flat top: keeps 0.45 mm of the tray wall under the rim
KEYS = {"SW1": (15.7, 6.5), "SW4": (7.2, 14.5), "SW3": (15.7, 14.5), "SW5": (24.2, 14.5), "SW2": (15.7, 22.5)}
KEY_TOP = 4.3           # KSC741J actuator top (DigiKey: 4.30 mm off the board, 0.4 mm travel)
KEY_HOLE, KEY_CAP, KEY_PROUD = 6.4, 5.8, 0.6
KEY_RELIEF, MEMBRANE_T = 8.0, 0.4    # unclamped, thinned ring around each cap so it can travel
WEB_T, WEB_POCKET, SKIRT_W, SKIRT_SQUEEZE, STEM_D = 0.7, 0.4, 1.0, 0.3, 3.0
PC_T, WIN_LEDGE, WIN_POCKET = 0.75, 0.8, 0.8
WINDOWS = {   # x0, y0, x1, y1, corner radius (board coordinates)
    "display": (44.0, 7.2, 63.0, 53.6, 1.5),      # 10 x 8 LEDs, the driver and its label
    "xmos": (25.5, 61.5, 37.0, 78.0, 1.5),        # XU316 and its label
}
LED_WINDOW = (60.4, 69.0, 3.0)                    # status LED D7, round
VENT = (36.0, 22.0)

Z_FLOOR_IN = -PCB_T
Z_BOT = Z_FLOOR_IN - FLOOR
Z_TOP = Z_LID + LID_T


def P(x, y):
    return (x, -y)


def outline(top=0.0, bot=0.0):
    """board outline (true arcs) with the top edge moved up by `top` and the bottom edge down by `bot`"""
    t, b = -top, bot
    s = math.sqrt(0.5)
    w = (cq.Workplane("XY").moveTo(*P(6, t)).lineTo(*P(58, t))
         .threePointArc(P(58 + 6 * s, 6 + t - 6 * s), P(64, 6 + t))
         .lineTo(*P(64, 89 + b))
         .threePointArc(P(58 + 6 * s, 89 + b + 6 * s), P(58, 95 + b))
         .lineTo(*P(13, 95 + b))
         .threePointArc(P(13 - s, 94 + b + s), P(12, 94 + b))
         .lineTo(*P(12, 58))
         .threePointArc(P(11 + s, 58 - s), P(11, 57))
         .lineTo(*P(1, 57))
         .threePointArc(P(1 - s, 56 + s), P(0, 56))
         .lineTo(*P(0, 6 + t))
         .threePointArc(P(6 - 6 * s, 6 + t - 6 * s), P(6, t))
         .close())
    return w


def prism(make_wire, d, z0, z1):
    """offset a closed outline (a fresh one from make_wire()) by d and extrude it from z0 to z1"""
    w = make_wire()
    w = w.offset2D(d, "arc") if d else w
    return w.extrude(z1 - z0).translate((0, 0, z0))


def rrect(x0, y0, x1, y1, r, z0, z1):
    (cx, cy), w, h = P((x0 + x1) / 2, (y0 + y1) / 2), x1 - x0, y1 - y0
    return (cq.Workplane("XY").center(cx, cy).rect(w, h).extrude(z1 - z0).edges("|Z").fillet(r)
            .translate((0, 0, z0)))


def cyl(x, y, d, z0, z1):
    return cq.Workplane("XY").center(*P(x, y)).circle(d / 2).extrude(z1 - z0).translate((0, 0, z0))


def ybar(x0, x1, y0, y1, z0, z1):
    """axis-aligned box in board coordinates"""
    (cx, cy) = P((x0 + x1) / 2, (y0 + y1) / 2)
    return cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0).translate((cx, cy, (z0 + z1) / 2))


def stadium_y(cx, zc, w, h, y0, y1):
    """stadium cross-section in the XZ plane, along board +y from y0 to y1"""
    r = h / 2
    sk = cq.Workplane("XZ", origin=(0, -y0, 0)).center(cx, zc).slot2D(w, h, 0)
    return sk.extrude(y1 - y0)          # XZ normal is -Y = board +y


def cyl_y(cx, zc, d, y0, y1):
    return cq.Workplane("XZ", origin=(0, -y0, 0)).center(cx, zc).circle(d / 2).extrude(y1 - y0)


# ---------------------------------------------------------------- 2D outlines
board = lambda: outline()
swept = lambda: outline(top=SLIDE)
outer = lambda: outline(top=SLIDE, bot=BOT_EXTRA)
OUTER_D = CLR + WALL


def keys_union_2d(grow):
    """union of the keys' footprints (switch bodies + pads, from the courtyards) grown by `grow`"""
    hs = {h["ref"]: h for h in json.load(open(HEIGHTS))}
    wp = None
    for ref in KEYS:
        x0, y0, x1, y1 = hs[ref]["box"]
        s = rrect(x0 - grow, y0 - grow, x1 + grow, y1 + grow, max(0.3, grow), 0, 1)
        wp = s if wp is None else wp.union(s)
    return wp


# ---------------------------------------------------------------- tray
def make_tray():
    t = prism(outer, OUTER_D, Z_BOT, Z_LID)
    t = t.cut(prism(swept, CLR, Z_FLOOR_IN, Z_LID + 1))
    for ref, x in USB.items():
        face = USB_EDGE + FLANGE_D - FLANGE_SQUEEZE           # flange presses on this face
        t = t.cut(ybar(x - FLANGE_W / 2 - 0.2, x + FLANGE_W / 2 + 0.2, USB_EDGE - 0.5, face,
                       FLANGE_Z0 - 0.2, FLANGE_Z0 + FLANGE_H + 0.2))
        t = t.cut(stadium_y(x, NOSE_ZC, NOSE_W + 0.2, NOSE_H + 0.2, face - 0.1, 100.0))
    jx, jz = JACK
    t = t.cut(cyl_y(jx, jz, JACK_BARREL_D + 0.2, 56.5, 61.0))
    t = t.cut(cyl_y(jx, jz, GROMMET_D, JACK_FRONT + LIP_T - GROMMET_L, 61.0).intersect(
        ybar(jx - 5, jx + 5, 55, 62, -5, GROMMET_ZMAX)))
    # phone side: MagSafe ring recess
    ring = cyl(*MAG_C, MAG_OD, Z_BOT - 1, Z_BOT + MAG_T).cut(cyl(*MAG_C, MAG_ID, Z_BOT - 2, Z_BOT + MAG_T + 1))
    t = t.cut(ring)
    # blind M2 threads in the floor (tap drill shown)
    for x, y in HOLES.values():
        t = t.cut(cyl(x, y, TAP_D, Z_FLOOR_IN - TAP_DEPTH, Z_FLOOR_IN + 0.1))
    return t


# ---------------------------------------------------------------- lid
def make_lid():
    l = prism(outer, OUTER_D, Z_LID, Z_TOP)
    # seal groove over the rim
    g = prism(swept, CLR + GROOVE_IN + GROOVE_W, Z_LID - 0.1, Z_LID + GROOVE_D).cut(
        prism(swept, CLR + GROOVE_IN, Z_LID - 0.2, Z_LID + GROOVE_D + 0.1))
    l = l.cut(g)
    # windows: through opening + pocket for the PC plate from inside
    for name, (x0, y0, x1, y1, r) in WINDOWS.items():
        l = l.cut(rrect(x0, y0, x1, y1, r, Z_LID - 1, Z_TOP + 1))
        l = l.cut(rrect(x0 - WIN_LEDGE, y0 - WIN_LEDGE, x1 + WIN_LEDGE, y1 + WIN_LEDGE, r + WIN_LEDGE,
                        Z_LID - 1, Z_LID + WIN_POCKET))
    lx, ly, ld = LED_WINDOW
    l = l.cut(cyl(lx, ly, ld, Z_LID - 1, Z_TOP + 1)).cut(cyl(lx, ly, ld + 2 * WIN_LEDGE, Z_LID - 1, Z_LID + WIN_POCKET))
    # keypad: five holes and the web pocket
    for x, y in KEYS.values():
        l = l.cut(rrect(x - KEY_HOLE / 2, y - KEY_HOLE / 2, x + KEY_HOLE / 2, y + KEY_HOLE / 2, 1.2, Z_LID - 1, Z_TOP + 1))
    web = keys_union_2d(SKIRT_GROW + SKIRT_W + 0.4)
    l = l.cut(prism_from(web, Z_LID - 1, Z_LID + WEB_POCKET))
    for x, y in KEYS.values():           # relief: the web is clamped only over the skirt, not round the caps
        h = KEY_RELIEF / 2
        l = l.cut(rrect(x - h, y - h, x + h, y + h, 1.5, Z_LID - 1, Z_LID + WEB_POCKET + 0.4))
    # vent: 1 mm hole, recess for a 6 mm ePTFE adhesive vent inside
    l = l.cut(cyl(*VENT, 1.0, Z_LID - 1, Z_TOP + 1)).cut(cyl(*VENT, 7.0, Z_LID - 1, Z_LID + 0.2))
    # bosses down to the board, M2 clearance, countersink on top
    for x, y in HOLES.values():
        l = l.union(cyl(x, y, BOSS_D, 0.0, Z_LID + 0.01))
        l = l.cut(cyl(x, y, SCREW_CLR, -0.5, Z_TOP + 1))
        csk = (cq.Workplane("XY").center(*P(x, y)).circle(SCREW_CLR / 2).workplane(offset=(CSK_D - SCREW_CLR) / 2)
               .circle(CSK_D / 2).loft().translate((0, 0, Z_TOP - (CSK_D - SCREW_CLR) / 2)))
        l = l.cut(csk).cut(cyl(x, y, CSK_D, Z_TOP, Z_TOP + 1))
    return l


def prism_from(wp, z0, z1):
    """a footprint solid (any z) re-extruded from z0 to z1"""
    f = wp.faces("<Z").val()
    return cq.Workplane("XY").add(f).wires().toPending().extrude(z1 - z0).translate((0, 0, z0 - f.Center().z))


SKIRT_GROW = 0.7        # skirt inner edge from the switches' courtyards (outside the key reliefs)


# ---------------------------------------------------------------- keypad (TPU 95A)
def make_keypad():
    web_out = keys_union_2d(SKIRT_GROW + SKIRT_W + 0.3)
    skirt_in = keys_union_2d(SKIRT_GROW)
    z_web_top = Z_LID + WEB_POCKET
    z_web_bot = z_web_top - WEB_T
    k = prism_from(web_out, z_web_bot, z_web_top)
    for x, y in KEYS.values():           # thin membrane ring between the cap and the relief edge
        h, c = KEY_RELIEF / 2, KEY_CAP / 2
        ring = rrect(x - h, y - h, x + h, y + h, 1.5, z_web_bot - 0.1, z_web_top - MEMBRANE_T).cut(
            rrect(x - c, y - c, x + c, y + c, 1.0, z_web_bot - 0.2, z_web_top))
        k = k.cut(ring)
    sk = prism_from(web_out, -SKIRT_SQUEEZE, z_web_bot + 0.01).cut(prism_from(skirt_in, -1, z_web_bot + 0.5))
    k = k.union(sk)
    for x, y in KEYS.values():
        cap = rrect(x - KEY_CAP / 2, y - KEY_CAP / 2, x + KEY_CAP / 2, y + KEY_CAP / 2, 1.0, z_web_top - 0.01,
                    Z_TOP + KEY_PROUD)
        cap = cap.faces(">Z").edges().fillet(0.4)
        k = k.union(cap).union(cyl(x, y, STEM_D, KEY_TOP + 0.1, z_web_bot + 0.01))
    return k


# ---------------------------------------------------------------- small parts
def make_windows():
    parts = {}
    for name, (x0, y0, x1, y1, r) in WINDOWS.items():
        e = WIN_LEDGE - 0.1
        parts["window_" + name] = rrect(x0 - e, y0 - e, x1 + e, y1 + e, r + e, Z_LID + WIN_POCKET - PC_T, Z_LID + WIN_POCKET)
    lx, ly, ld = LED_WINDOW
    parts["window_led"] = cyl(lx, ly, ld + 2 * WIN_LEDGE - 0.2, Z_LID + WIN_POCKET - PC_T, Z_LID + WIN_POCKET)
    return parts


def make_grommet():
    jx, jz = JACK
    y0 = JACK_FRONT + LIP_T - GROMMET_L
    g = cyl_y(jx, jz, GROMMET_D - 0.05, y0, JACK_FRONT + LIP_T).intersect(
        ybar(jx - 5, jx + 5, 55, 62, -5, GROMMET_ZMAX - 0.03))
    g = g.cut(cyl_y(jx, jz, JACK_BARREL_D - 0.1, y0 - 0.1, JACK_FRONT))      # hugs the barrel
    g = g.cut(cyl_y(jx, jz, LIP_HOLE, y0, JACK_FRONT + LIP_T + 0.1))         # wipes the plug sleeve
    return g


def make_jack_cap():
    """TPU stopper for the jack seal while nothing is plugged in; short, so it never reaches the
    jack's tip switch (the DAC would see a plug)"""
    jx, jz = JACK
    y0 = JACK_FRONT + LIP_T
    head = cyl_y(jx, jz, 6.5, y0, y0 + 1.0)
    tab = (cq.Workplane("XY").box(2.0, 3.0, 4.0).translate((jx, -(y0 + 2.5), jz)))
    stem = cyl_y(jx, jz, LIP_HOLE + 0.25, y0 - 2.5, y0 + 0.01)
    return head.union(tab).union(stem)


def make_lock_strip():
    """fills the slide gap along the top edge once the board sits on the ports"""
    return ybar(7.0, 57.0, -SLIDE - CLR + 0.05, -0.05, Z_FLOOR_IN + 0.05, Z_LID - 0.1)


# ---------------------------------------------------------------- checks
def keep_out_report(keypad, lid):
    """keypad skirt and lid bosses against every other part's courtyard on the board"""
    hs = json.load(open(HEIGHTS))
    bad = []
    skirt_ring = prism_from(keys_union_2d(SKIRT_GROW + SKIRT_W + 0.3), -0.3, 0.2).cut(
        prism_from(keys_union_2d(SKIRT_GROW), -1, 1))
    for h in hs:
        if h["ref"] in KEYS:
            continue
        x0, y0, x1, y1 = h["box"]
        b = ybar(x0, x1, y0, y1, -0.2, max(h["z"], 0.3))
        if skirt_ring.intersect(b).val().Volume() > 1e-4:
            bad.append(("skirt", h["ref"]))
        for hn, (hx, hy) in HOLES.items():
            if (max(x0, min(hx, x1)) - hx) ** 2 + (max(y0, min(hy, y1)) - hy) ** 2 < (BOSS_D / 2 + 0.2) ** 2:
                bad.append(("boss " + hn, h["ref"]))
    return bad


def interference(parts):
    """volume of each part inside the populated board (board top at z 0)"""
    a = cq.importers.importStep(BOARD_STEP).translate((0, 0, -PCB_T))
    board_solid = a.val()
    res = {}
    for name, p in parts.items():
        v = 0.0
        ps = p.val()
        for s in board_solid.Solids():
            bb1, bb2 = s.BoundingBox(), ps.BoundingBox()
            if bb1.xmax < bb2.xmin or bb2.xmax < bb1.xmin or bb1.ymax < bb2.ymin or bb2.ymax < bb1.ymin \
                    or bb1.zmax < bb2.zmin or bb2.zmax < bb1.zmin:
                continue
            try:
                v += ps.intersect(s).Volume()
            except Exception:
                pass
        res[name] = round(v, 3)
    return res


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    parts = {"tray": make_tray(), "lid": make_lid(), "keypad": make_keypad(), "jack_seal": make_grommet(),
             "lock_strip": make_lock_strip(), "jack_cap": make_jack_cap()}
    parts.update(make_windows())
    for name, p in parts.items():
        cq.exporters.export(p, os.path.join(OUT, "case30_%s.step" % name))
        if name in ("keypad", "jack_seal", "lock_strip", "jack_cap"):
            cq.exporters.export(p, os.path.join(OUT, "case30_%s.stl" % name), tolerance=0.02, angularTolerance=0.1)
    bb = parts["tray"].val().BoundingBox()
    print("case outside: %.2f x %.2f mm, %.2f mm thick (+%.1f key caps)" % (bb.xlen, bb.ylen, Z_TOP - Z_BOT, KEY_PROUD))
    for name, p in parts.items():
        print("  %-16s %8.1f mm3" % (name, p.val().Volume()))
    print("keep-out:", keep_out_report(parts["keypad"], parts["lid"]) or "clear")
    if "--check" in sys.argv:
        print("interference with the populated board (mm3):", interference(parts))
    # assembly (colours) for viewing
    asm = cq.Assembly()
    col = {"tray": (0.75, 0.76, 0.78), "lid": (0.75, 0.76, 0.78), "keypad": (0.15, 0.15, 0.16),
           "jack_seal": (0.15, 0.15, 0.16), "lock_strip": (0.3, 0.3, 0.3)}
    for name, p in parts.items():
        c = col.get(name, (0.85, 0.9, 1.0))
        asm.add(p, name=name, color=cq.Color(*c, 0.35 if name.startswith("window") else 1.0))
    asm.save(os.path.join(OUT, "case30_assembly.step"))


def drawings():
    """outline views (SVG) of the machined and printed parts, for quoting and checking"""
    os.makedirs(os.path.join(OUT, "drawings"), exist_ok=True)
    views = {"lid_top": ("lid", (0, 0, 1)), "lid_underside": ("lid", (0, 0, -1)), "tray_top": ("tray", (0, 0, 1)),
             "tray_bottom": ("tray", (0, 0, -1)), "tray_port_side": ("tray", (0, -1, 0)), "keypad_top": ("keypad", (0, 0, 1)),
             "keypad_side": ("keypad", (0, -1, 0))}
    made = {"lid": make_lid(), "tray": make_tray(), "keypad": make_keypad()}
    for name, (part, d) in views.items():
        obj = made[part]
        if d[1]:                                     # side views: board x across the page
            obj = obj.rotate((0, 0, 0), (0, 1, 0), 90)
        cq.exporters.export(obj, os.path.join(OUT, "drawings", "case30_%s.svg" % name), opt={
            "width": 900, "height": 1200, "marginLeft": 20, "marginTop": 20, "showAxes": False,
            "projectionDir": d, "strokeWidth": 0.15, "strokeColor": (30, 30, 30), "hiddenColor": (170, 170, 170),
            "showHidden": True})


if __name__ == "__main__" and "--drawings" in sys.argv:
    drawings()
