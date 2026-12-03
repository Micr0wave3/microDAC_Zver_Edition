"""4-layer PCB for the hi-fi revision: placement, pre-routes, fan-out, zones, silkscreen."""
import os, sys, json, uuid, math
import pcbnew
from shapely.geometry import Point, LineString, box, Polygon
from shapely.ops import unary_union
from pcblib import *
from design2 import PARTS, BY_REF, PROJECT, TITLE, REV, DATE

OUT = "/home/claude/" + PROJECT
PCB = os.path.join(OUT, PROJECT + ".kicad_pcb")
PRO = os.path.join(OUT, PROJECT + ".kicad_pro")
PRJLIB = os.path.join(OUT, PROJECT + ".pretty")

_ns = uuid.UUID("6f1e3c2a-1d0b-4c55-9a77-2b6d3f0e9c11")
def U(key):
    return str(uuid.uuid5(_ns, "v2-" + key))

GLOBAL_NETS = {"GND"}
def kname(name):
    return name if name in GLOBAL_NETS or name.startswith("/") else "/" + name

# ------------------------------------------------------------------ project / rules (JLCPCB 4-layer capable)
def write_project():
    tmp = "/tmp/_proj2/_p.kicad_pcb"
    os.makedirs("/tmp/_proj2", exist_ok=True)
    b = pcbnew.NewBoard(tmp)
    pcbnew.SaveBoard(tmp, b)
    pro = json.load(open(tmp.replace(".kicad_pcb", ".kicad_pro")))
    ds = pro["board"]["design_settings"]
    ds["rules"].update({
        "min_clearance": 0.1, "min_track_width": 0.1, "min_copper_edge_clearance": 0.3,
        "min_via_diameter": 0.45, "min_through_hole_diameter": 0.2, "min_via_annular_width": 0.1,
        "min_hole_clearance": 0.2, "min_hole_to_hole": 0.25, "min_silk_clearance": 0.0,
    })
    ds["track_widths"] = [0.0, 0.15, 0.25, 0.4, 0.6]
    ds["via_dimensions"] = [{"diameter": 0.0, "drill": 0.0}, {"diameter": 0.5, "drill": 0.25}]
    ds["diff_pair_dimensions"] = [{"width": 0.0, "gap": 0.0, "via_gap": 0.0}, {"width": 0.25, "gap": 0.15, "via_gap": 0.25}]
    ns = pro["net_settings"]
    base = dict(ns["classes"][0])
    base.update({"clearance": 0.127, "track_width": 0.15, "via_diameter": 0.5, "via_drill": 0.25})
    power = dict(base, name="Power", track_width=0.2, clearance=0.127)
    core = dict(base, name="Core", track_width=0.5, clearance=0.15)
    audio = dict(base, name="Audio", track_width=0.2, clearance=0.15)
    usb = dict(base, name="USB", track_width=0.25, clearance=0.127, diff_pair_width=0.25, diff_pair_gap=0.15)
    clk = dict(base, name="Clock", track_width=0.15, clearance=0.15)
    gnd = dict(base, name="GND", track_width=0.3)
    ns["classes"] = [base, power, core, audio, usb, clk, gnd]
    pw = ["VBUS_PHONE", "VBUS_CHG", "VSYS", "SINK_MID", "+5V", "+1V8_D", "+3V3_USB", "+1V8_VCP", "+1V8_A", "+3V3_VP", "+1V8_CLK", "+1V8_DAC",
          "SW_1V8", "SW_0V9", "PLL_AVDD", "NEG_VA", "VCP_FILT_P", "VCP_FILT_N", "FLYP_VA", "FLYN_VA",
          "FLYP_VCP", "FLYC_VCP", "FLYN_VCP", "FILT_P", "FILT_N"]
    ns["netclass_patterns"] = (
        [{"netclass": "Power", "pattern": kname(p)} for p in pw] +
        [{"netclass": "Core", "pattern": kname("+0V9")}] +
        [{"netclass": "Audio", "pattern": kname(p)} for p in ["HP_L", "HP_R"]] +
        [{"netclass": "USB", "pattern": kname(p)} for p in ["USB_DP", "USB_DM", "CC1", "CC2"]] +
        [{"netclass": "Clock", "pattern": kname(p)} for p in ["MCLK", "DAC_MCLK", "MCLK_X", "OSC_48", "OSC_44"]] +
        [{"netclass": "GND", "pattern": "GND"}])
    pro["meta"]["filename"] = PROJECT + ".kicad_pro"
    pro["sheets"] = [[U("root-sheet"), ""]]
    pro["boards"] = []
    json.dump(pro, open(PRO, "w"), indent=2)

write_project()

# ------------------------------------------------------------------ board
board = pcbnew.NewBoard(PCB)
board.SetCopperLayerCount(4)
ds = board.GetDesignSettings()
ds.SetBoardThickness(mm(1.6))
tb = board.GetTitleBlock()
tb.SetTitle(TITLE); tb.SetRevision(REV); tb.SetDate(DATE)
tb.SetComment(0, "XMOS XU316 + Cirrus CS43131, bus powered, one 3.5 mm output")
tb.SetComment(1, "64 x 95 mm, 4 layers (sig/GND/PWR/sig), all parts on top")
outline(board)
ds.SetAuxOrigin(P(0, BH)); ds.SetGridOrigin(P(0, BH))

nets = {}
def net(name):
    name = kname(name)
    if name not in nets:
        n = pcbnew.NETINFO_ITEM(board, name)
        board.Add(n)
        nets[name] = n
    return nets[name]

MANUAL = {
    # connectors: USB-C centred on the bottom edge; the 3.5 mm jack sits above the plug notch,
    # its mouth facing down into the notch so a 9 x 35 mm plug lies inside the board outline
    "J1": (BW / 2, 91.85, 0), "J2": (6.0, 51.0, 180),
    # USB engine straight above the USB-C connector (same relative geometry as rev 2.0)
    "U9": (30.5, 73.0, 0), "U1": (31.6, 82.8, 270), "R1": (28.6, 83.5, 90), "R2": (34.2, 82.2, 90),
    "FB1": (37.3, 85.5, 0), "C1": (40.3, 84.6, 90), "Y1": (24.8, 80.2, 0), "U10": (20.0, 64.5, 0),
    "U4": (40.0, 77.0, 0), "J3": (49.0, 89.0, 90),
    # DAC next to the jack, headphone pins facing it; its low-noise supplies around it
    "U13": (22.0, 42.0, 270), "U6": (22.0, 33.5, 0), "U5": (19.0, 49.5, 0), "U7": (25.5, 49.5, 0),
    # audio clocks between the DAC and the XMOS
    "X1": (31.0, 53.0, 0), "X2": (36.5, 53.0, 0), "U12": (33.8, 57.0, 90), "U11": (40.5, 49.0, 0),
    "U8": (41.0, 55.0, 0),
    # switching regulators on the right, away from the analog section
    "U2": (45.0, 63.0, 0), "L1": (50.6, 63.0, 90), "U3": (45.0, 70.0, 0), "L2": (50.6, 70.0, 90),
    "H1": (4.5, 4.5, 0), "H2": (BW - 4.5, 4.5, 0), "H3": (17.0, BH - 4.5, 0), "H4": (BW - 4.5, BH - 4.5, 0),
}

FP = {}
def load_fp(p):
    lib, name = p["fp"].split(":")
    path = PRJLIB if lib == PROJECT else FPLIB + lib + ".pretty"
    fp = pcbnew.FootprintLoad(path, name)
    assert fp is not None, p["fp"]
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    fp.SetReference(p["ref"]); fp.SetValue(p["value"])
    fp.SetPath(pcbnew.KIID_PATH("/" + U("sym" + p["ref"])))
    fp.SetProperty("Sheetfile", PROJECT + ".kicad_sch"); fp.SetProperty("Sheetname", "")
    if p.get("mpn"):
        fp.SetProperty("MPN", p["mpn"])
    for pad in fp.Pads():
        n = p["nets"].get(pad.GetNumber())
        if n:
            pad.SetNet(net(n))
    # dense board: reference designators live on the fab layer (assembly drawing), not the silkscreen
    fp.Reference().SetLayer(pcbnew.F_Fab)
    fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.5), mm(0.5)))
    fp.Reference().SetTextThickness(mm(0.08))
    for it in fp.GraphicalItems():
        if it.GetClass() in ("FP_TEXT", "PCB_TEXT") and it.GetLayer() == pcbnew.F_Fab and "REFERENCE" in it.GetShownText().upper():
            it.SetVisible(False)
    if p["ref"] in ("U13", "Y1"):
        # exposed pads / thermal-via pads and the crystal case ground: solid connection to the pours
        fp.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    if p["ref"] in ("J1", "J2"):
        fp.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    return fp

def set_pose(fp, x, y, r):
    fp.SetPosition(P(x, y)); fp.SetOrientationDegrees(r)

def bbox_poly(fp, grow=0.0):
    bb = fp.GetBoundingBox(False, False)
    return box(pcbnew.ToMM(bb.GetLeft()) - OX - grow, pcbnew.ToMM(bb.GetTop()) - OY - grow,
               pcbnew.ToMM(bb.GetRight()) - OX + grow, pcbnew.ToMM(bb.GetBottom()) - OY + grow)

placed = []
for ref, (x, y, r) in MANUAL.items():
    fp = load_fp(BY_REF[ref]); set_pose(fp, x, y, r); board.Add(fp); FP[ref] = fp
    placed.append(bbox_poly(fp, 0.1))
    if ref in ("J1", "J2"):
        # connectors overhang the bottom edge: drop their silk lines near or past the edge
        keep_in = board_polygon(1.0)
        for it in [i for i in fp.GraphicalItems()]:
            if it.GetLayer() == pcbnew.F_SilkS and it.GetClass() in ("FP_SHAPE", "MGRAPHIC"):
                bb = it.GetBoundingBox()
                bbp = box(pcbnew.ToMM(bb.GetLeft()) - OX, pcbnew.ToMM(bb.GetTop()) - OY,
                          pcbnew.ToMM(bb.GetRight()) - OX + 1e-3, pcbnew.ToMM(bb.GetBottom()) - OY + 1e-3)
                if not keep_in.contains(bbp):
                    fp.Remove(it)

def pad(ref, num):
    for pd in FP[ref].Pads():
        if pd.GetNumber() == num:
            return pd
    raise KeyError(ref + "." + num)

def padpos(ref, num):
    return L(pad(ref, num).GetPosition())

inner = Polygon(rounded_rect_poly(0.0)).buffer(-0.8)
_jx = MANUAL["J1"][0]
_hx, _hy = MANUAL["J2"][:2]
JACK_BOX = box(_hx - 6.0, _hy - 9.5, _hx + 6.0, _hy + 6.5)
NO_PLACE = [box(_jx - 4.7, 85.0, _jx + 4.7, 95.5),   # USB-C shell + its fan-out area
            JACK_BOX]                               # under the jack

# USB 2.0 pair from the ESD array to the XU316 (pins 28 = D-, 29 = D+): 0.25 mm tracks, 0.4 mm pitch
_p1, _p3 = padpos("U1", "1"), padpos("U1", "3")
_p28, _p29 = padpos("U9", "28"), padpos("U9", "29")
USB_DP_PATH = [_p1, (_p1[0], 79.0), (_p29[0], 79.0 - (_p29[0] - _p1[0])), _p29]
_dmx = _p28[0] - 0.35
USB_DM_PATH = [_p3, (_p3[0], 80.584), (_dmx, 79.084), (_dmx, 78.834), (_p28[0], 78.834 - (_p28[0] - _dmx)), _p28]
NO_PLACE.append(LineString(USB_DP_PATH).buffer(0.45))
NO_PLACE.append(LineString(USB_DM_PATH).buffer(0.45))
# escape ring around the XU316: every pin row needs room to fan out and drop vias,
# so no passives and no fan-out vias within 1.4 mm of the pin ends
_ux, _uy = MANUAL["U9"][:2]
ESCAPE_RING = box(_ux - 5.3, _uy - 5.3, _ux + 5.3, _uy + 5.3).difference(box(_ux - 3.95, _uy - 3.95, _ux + 3.95, _uy + 3.95))
NO_PLACE.append(ESCAPE_RING)
# same idea for the CS43131 (pins end 2.85 mm from its centre)
_dx, _dy = MANUAL["U13"][:2]
ESCAPE_RING_DAC = box(_dx - 4.0, _dy - 4.0, _dx + 4.0, _dy + 4.0).difference(box(_dx - 2.9, _dy - 2.9, _dx + 2.9, _dy + 2.9))
NO_PLACE.append(ESCAPE_RING_DAC)

def auto_place(ref, anchor, center=None, dmin=0.9, dmax=7.0, fixed_rot=None):
    """Place a 2-pad passive near anchor (ref,pin) or (x,y), pointing its pad 1 at the anchor."""
    fp = load_fp(BY_REF[ref]); board.Add(fp); FP[ref] = fp
    if isinstance(anchor[0], str):
        ax, ay = padpos(*anchor)
        cx, cy = center or L(FP[anchor[0]].GetPosition())
    else:
        ax, ay = anchor
        cx, cy = center
    dx, dy = ax - cx, ay - cy
    n = math.hypot(dx, dy) or 1.0
    dx, dy = dx / n, dy / n
    # snap to the dominant axis so parts line up with IC edges
    if abs(dx) >= abs(dy):
        dirs = [((1.0 if dx > 0 else -1.0), 0.0)]
    else:
        dirs = [(0.0, (1.0 if dy > 0 else -1.0))]
    dirs += [d_ for d_ in [(1.0, 0.0), (-1.0, 0.0), (0.0, 1.0), (0.0, -1.0)] if d_ not in dirs]
    for attempt, (ux, uy) in enumerate(dirs):
        px, py = -uy, ux
        rot = fixed_rot
        if rot is None:
            rot = {(1.0, 0.0): 0, (-1.0, 0.0): 180, (0.0, 1.0): 270, (0.0, -1.0): 90}[(ux, uy)]
        d = dmin
        while d <= (dmax if attempt == 0 else dmax + 3):
            for s in [0, 0.6, -0.6, 1.2, -1.2, 1.8, -1.8, 2.4, -2.4, 3.0, -3.0, 3.6, -3.6]:
                x = ax + ux * d + px * s
                y = ay + uy * d + py * s
                set_pose(fp, round(x, 2), round(y, 2), rot)
                poly = bbox_poly(fp, 0.12)
                if not inner.contains(poly):
                    continue
                if any(poly.intersects(q) for q in placed + NO_PLACE):
                    continue
                placed.append(poly)
                if attempt:
                    print("  note: %s placed off-axis near %s" % (ref, anchor))
                return fp
            d += 0.25
    raise RuntimeError("could not place " + ref)

# ---- XMOS support
for ref, pin in [("C22", "4"), ("C23", "12"), ("C24", "19"), ("C25", "27"), ("C26", "34"), ("C27", "42"),
                 ("C28", "49"), ("C29", "57"), ("C31", "8"), ("C32", "38"), ("C33", "52"), ("C34", "17"),
                 ("C35", "26"), ("C36", "31"), ("C37", "30"), ("FB2", "22"), ("R10", "15"), ("R11", "16"),
                 ("R12", "21"), ("R16", "44"), ("R17", "45"), ("R21", "32"), ("R14", "36"), ("R15", "37"),
                 ("R18", "9"), ("R19", "10"), ("R20", "13"), ("R25", "14")]:
    # bottom- and right-row parts sit 2.0-2.4 mm out so the JTAG, PLL, clock and xSCOPE pins have an
    # escape channel for vias
    auto_place(ref, ("U9", pin), dmin=2.4 if 16 <= int(pin) <= 30 else 2.0 if 31 <= int(pin) <= 45 else 0.9)
auto_place("C21", ("FB2", "2"))
auto_place("C39", ("R12", "1"))
auto_place("C30", ("U9", "57"), dmin=2.5)
auto_place("C38", ("U9", "8"), dmin=2.5)
auto_place("C19", ("Y1", "1")); auto_place("C20", ("Y1", "3"))
auto_place("R13", ("U10", "1")); auto_place("C40", ("U10", "8"))
auto_place("C6", ("U4", "1")); auto_place("C7", ("U4", "5"))
# ---- DAC support
for ref, pin in [("C45", "5"), ("C46", "6"), ("C47", "9"), ("C48", "10"), ("C53", "7"), ("C54", "7"),
                 ("C59", "4"), ("C60", "4"), ("C61", "31"), ("C49", "21"), ("C50", "18"), ("C51", "24"),
                 ("C52", "20"), ("C55", "25"), ("C56", "25"), ("C57", "26"), ("C58", "26"), ("R24", "37")]:
    auto_place(ref, ("U13", pin))
auto_place("FB3", ("C59", "1"))
# ---- clocks
auto_place("R22", ("X1", "3")); auto_place("R23", ("X2", "3"))
auto_place("C41", ("X1", "4")); auto_place("C42", ("X2", "4"))
auto_place("R26", ("U11", "2")); auto_place("C43", ("U11", "5")); auto_place("C44", ("U12", "5"))
# ---- regulators
for u, refs in [("U6", ["C11", "C12"]), ("U7", ["C14", "C15"]), ("U8", ["C17", "C18"])]:
    auto_place(refs[0], (u, "1")); auto_place(refs[1], (u, "5"))
auto_place("C8", ("U5", "1")); auto_place("C9", ("U5", "5"))
auto_place("C2", ("U2", "4")); auto_place("C3", ("L1", "2")); auto_place("R3", ("U2", "5")); auto_place("R4", ("U2", "5"))
auto_place("C4", ("U3", "4")); auto_place("C5", ("L2", "2")); auto_place("R5", ("U3", "5")); auto_place("R6", ("U3", "5"))

missing = [p["ref"] for p in PARTS if p["ref"] not in FP]
assert not missing, missing

# ================================================================== pre-routes
F, B, IN1, IN2 = pcbnew.F_Cu, pcbnew.B_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu
def T(netname, layer, pts, w):
    for a, b in zip(pts, pts[1:]):
        t = track(board, net(netname), layer, a, b, w); t.SetLocked(True)
def V(netname, at, d=0.5, drill=0.25):
    v = via(board, net(netname), at, d, drill); v.SetLocked(True)
    return v

# --- XU316 VDD pins tied straight into the adjacent VDD paddle
ux, uy = MANUAL["U9"][:2]
for pin, (sx, sy, ex, ey) in {"4": (-3.1, -1.6, -2.75, -1.6), "12": (-3.1, 1.6, -2.75, 1.6),
                             "19": (-1.6, 3.1, -1.6, 2.75), "27": (1.6, 3.1, 1.6, 2.75),
                             "34": (3.1, 1.6, 2.75, 1.6), "42": (3.1, -1.6, 2.75, -1.6),
                             "49": (1.6, -3.1, 1.6, -2.75), "57": (-1.6, -3.1, -1.6, -2.75)}.items():
    T("+0V9", F, [(ux + sx, uy + sy), (ux + ex, uy + ey)], 0.2)

# --- CS43131 ground pins tied straight into the exposed pad (which has its own via array)
dx_, dy_ = MANUAL["U13"][:2]
for num in ("8", "12", "13", "15", "17", "19", "22", "30", "35"):
    px_, py_ = padpos("U13", num)
    lx, ly = px_ - dx_, py_ - dy_
    if abs(lx) > abs(ly):
        end = (dx_ + (1.75 if lx > 0 else -1.75), py_)
        start = (dx_ + (2.1 if lx > 0 else -2.1), py_)
    else:
        end = (px_, dy_ + (1.75 if ly > 0 else -1.75))
        start = (px_, dy_ + (2.1 if ly > 0 else -2.1))
    T("GND", F, [start, end], 0.15)

# --- USB-C contact fan-out (same proven pattern as rev 1, J1 at x=44.5)
jx = MANUAL["J1"][0]; o = jx - 29.0; py = 87.805
T("USB_DP", F, [(28.75 + o, py), (28.75 + o, 86.3), (29.75 + o, 86.3)], 0.2)
T("USB_DP", F, [(29.75 + o, py), (29.75 + o, 86.3), (29.55 + o, 86.1), padpos("U1", "6")], 0.2)
T("USB_DM", F, [(29.25 + o, py), (29.25 + o, 86.85)], 0.2)
V("USB_DM", (29.25 + o, 86.85))
T("USB_DM", B, [(29.25 + o, 86.85), (28.25 + o, 85.85), (28.25 + o, 85.7)], 0.2)
V("USB_DM", (28.25 + o, 85.7))
T("USB_DM", F, [(28.25 + o, py), (28.25 + o, 85.7), (27.65 + o, 85.1), padpos("U1", "4")], 0.2)
T("CC1", F, [(27.75 + o, py), (27.75 + o, 86.9), (27.2 + o, 86.35), (27.2 + o, 85.6), padpos("R1", "1")], 0.2)
T("CC2", F, [(30.75 + o, py), (30.75 + o, 84.3), padpos("R2", "1")], 0.2)
T("VBUS_IN", F, [(26.55 + o, py), (26.55 + o, 86.45)], 0.4); V("VBUS_IN", (26.55 + o, 86.45), 0.6, 0.3)
T("VBUS_IN", F, [(31.45 + o, py), (31.45 + o, 86.45)], 0.4); V("VBUS_IN", (31.45 + o, 86.45), 0.6, 0.3)
T("VBUS_IN", B, [(26.55 + o, 86.45), (26.55 + o, 84.9), (28.6 + o, 84.9), (31.45 + o, 84.9), (31.45 + o, 86.45)], 0.4)
V("VBUS_IN", (28.6 + o, 84.9), 0.6, 0.3)
T("VBUS_IN", F, [(28.6 + o, 84.9), padpos("U1", "5")], 0.4)
T("VBUS_IN", F, [(31.45 + o, 86.45), (32.4 + o, 85.5), padpos("FB1", "1")], 0.4)
# USB pair from the ESD to the XU316 (pins 28 = D-, 29 = D+), 0.25/0.15 coupled
dm, dp = padpos("U1", "3"), padpos("U1", "1")
p28, p29 = padpos("U9", "28"), padpos("U9", "29")
T("USB_DM", F, USB_DM_PATH, 0.25)
T("USB_DP", F, USB_DP_PATH, 0.25)
for gx in ((25.75 + o, 88.72), (32.25 + o, 88.72)):
    pass
T("GND", F, [padpos("J1", "A1"), (24.68 + o, 88.72)], 0.4)
T("GND", F, [padpos("J1", "A12"), (33.32 + o, 88.72)], 0.4)

# ================================================================== GND fan-out
CLR = 0.15
def pad_poly(pd):
    bb = pd.GetBoundingBox()
    return box(pcbnew.ToMM(bb.GetLeft()) - OX, pcbnew.ToMM(bb.GetTop()) - OY,
               pcbnew.ToMM(bb.GetRight()) - OX, pcbnew.ToMM(bb.GetBottom()) - OY)

def obstacles(exclude_pad=None, netname="GND"):
    obs = []
    kn = kname(netname) if netname else None
    for fp in board.GetFootprints():
        for pd in fp.Pads():
            if pd.GetNetname() == kn:
                continue
            if exclude_pad is not None and pd.GetPosition() == exclude_pad.GetPosition() and \
                    pd.GetParentFootprint().GetReference() == exclude_pad.GetParentFootprint().GetReference():
                continue
            obs.append(pad_poly(pd))
    for t in board.GetTracks():
        if t.GetNetname() == kn:
            continue
        if t.GetClass() == "PCB_VIA":
            obs.append(Point(L(t.GetPosition())).buffer(pcbnew.ToMM(t.GetWidth()) / 2))
        else:
            obs.append(LineString([L(t.GetStart()), L(t.GetEnd())]).buffer(pcbnew.ToMM(t.GetWidth()) / 2))
    return unary_union(obs)

def via_spots():
    pts = [Point(L(t.GetPosition())) for t in board.GetTracks() if t.GetClass() == "PCB_VIA"]
    for fp in board.GetFootprints():
        for pd in fp.Pads():
            if pd.GetDrillSize().x > 0:
                pts.append(Point(L(pd.GetPosition())).buffer(pcbnew.ToMM(pd.GetDrillSize().x) / 2))
    return pts

board_poly = Polygon(rounded_rect_poly(0.0)).buffer(-0.6)
no_go = unary_union([box(_jx - 5.1, 86.2, _jx + 5.1, 95), JACK_BOX, bbox_poly(FP["U9"], -0.2), ESCAPE_RING, ESCAPE_RING_DAC])
fanned = []
def fanout(ref, num, prefer=None, w=0.3, netname="GND", region=None):
    pd = pad(ref, num)
    c = L(pd.GetPosition())
    fpc = L(FP[ref].GetPosition())
    obs = obstacles(exclude_pad=pd, netname=netname)
    spots = via_spots()
    half = max(pcbnew.ToMM(pd.GetSize().x), pcbnew.ToMM(pd.GetSize().y)) / 2
    why = {}
    if prefer is not None:
        base = math.radians(prefer)
    elif abs(c[0] - fpc[0]) < 1e-3 and abs(c[1] - fpc[1]) < 1e-3:
        base = 0
    else:
        base = math.atan2(c[1] - fpc[1], c[0] - fpc[0])
    for dist in [half + 0.45, half + 0.6, half + 0.8, half + 1.0, half + 1.3, half + 1.7, half + 2.2, half + 2.8]:
        for k in range(24):
            a = base + (math.pi / 12) * ((k + 1) // 2) * (1 if k % 2 == 0 else -1)
            v = (round(c[0] + dist * math.cos(a), 3), round(c[1] + dist * math.sin(a), 3))
            vp = Point(v)
            if not board_poly.contains(vp) or no_go.contains(vp):
                why["edge/no_go"] = why.get("edge/no_go", 0) + 1; continue
            if region is not None and not region.contains(vp):
                why["region"] = why.get("region", 0) + 1; continue
            if vp.buffer(0.25 + CLR).intersects(obs):
                why["obs"] = why.get("obs", 0) + 1; continue
            if any(vp.distance(s) < 0.5 + 0.25 for s in spots):
                why["via"] = why.get("via", 0) + 1; continue
            if LineString([c, v]).buffer(w / 2 + CLR).intersects(obs):
                why["track"] = why.get("track", 0) + 1; continue
            t = track(board, net(netname), F, c, v, w); t.SetLocked(True)
            vv = via(board, net(netname), v, 0.5, 0.25); vv.SetLocked(True)
            fanned.append((ref, num))
            return v
    print("!! no fanout spot for", ref, num, c, why)

# 0.9 V core: every +0V9 pad outside the XU316 drops through a via into the In2 core pour
cx, cy = MANUAL["U9"][:2]
# island under the XU316 and its decoupling, joined to the 0.9 V buck (U3/L2) on the right
CORE_POLY = [(round(x, 3), round(y, 3)) for x, y in
             unary_union([box(23.5, 65.5, 38.5, 82.0), box(37.5, 66.5, 56.0, 74.5)]).exterior.coords[:-1]]
core_region = Polygon(CORE_POLY).buffer(-0.6)
for p in PARTS:
    if p["ref"] == "U9":
        continue
    for num, n in p["nets"].items():
        if n == "+0V9":
            fanout(p["ref"], num, w=0.4, netname="+0V9", region=core_region)

for p in PARTS:
    if p["ref"] in ("U9", "J1", "J2", "J3", "U13"):
        continue
    for num, n in p["nets"].items():
        if n == "GND" and not (p["lib"].startswith("Regulator_Linear:LT3042") and num == "11"):
            fanout(p["ref"], num)
for num in ("4", "6", "8", "10", "14", "16", "18", "20"):
    fanout("J3", num)
fanout("J2", "S", prefer=0)

# ================================================================== zones and keep-outs
pts = rounded_rect_poly(0.0)
zone(board, net("GND"), F, pts, clearance=0.2, name="GND_TOP", min_w=0.15)
zone(board, net("GND"), B, pts, clearance=0.2, name="GND_BOT", min_w=0.15)
zone(board, net("GND"), IN1, pts, clearance=0.2, name="GND_PLANE", min_w=0.15)
zone(board, net("GND"), IN2, pts, clearance=0.2, name="IN2_GND", min_w=0.15)
# 0.9 V core pour on In2: island under the XU316 plus the feed from the buck (one polygon)
zone(board, net("+0V9"), IN2, CORE_POLY, clearance=0.2, name="CORE_0V9", priority=2, min_w=0.15)

def keepout(name, layers, poly, tracks=True, vias=False):
    ko = pcbnew.ZONE(board)
    ko.SetIsRuleArea(True)
    ko.SetDoNotAllowTracks(tracks); ko.SetDoNotAllowVias(vias); ko.SetDoNotAllowCopperPour(False)
    ko.SetDoNotAllowPads(False); ko.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET()
    for l in layers:
        ls.AddLayer(l)
    ko.SetLayerSet(ls); ko.SetZoneName(name)
    ol = ko.Outline(); ol.NewOutline()
    for (x, y) in poly:
        ol.Append(mm(OX + x), mm(OY + y))
    board.Add(ko)

keepout("USB_C_SHELL", [F, B, IN1, IN2], [(_jx - 3.7, 88.6), (_jx + 3.7, 88.6), (_jx + 3.7, BH), (_jx - 3.7, BH)],
        tracks=True, vias=True)
keepout("PLANES_NO_TRACKS", [IN1, IN2], pts, tracks=True, vias=False)

# ================================================================== silkscreen
FS, BS = pcbnew.F_SilkS, pcbnew.B_SilkS
text(board, FS, "HI-FI USB-C DAC", BW / 2, 22.0, size=2.5, thick=0.4)
text(board, FS, "XMOS XU316  |  CS43131  |  rev " + REV, BW / 2, 26.0, size=1.1, thick=0.17)
text(board, FS, "PHONES", _hx, 40.6, size=0.9, thick=0.14)
text(board, FS, "TO PHONE", 41.0, 93.6, size=0.8, thick=0.13)
text(board, FS, "XTAG", MANUAL["J3"][0], 84.6, size=0.8, thick=0.13)
# MagSafe ring guide on the back, raised so the ring clears the plug notch
cxb, cyb = BW / 2, 35.0          # ring clears the jack locating-peg holes by 0.5 mm
circle(board, BS, (cxb, cyb), 27.0, 0.2); circle(board, BS, (cxb, cyb), 23.0, 0.2)
seg(board, BS, (cxb - 1.5, cyb), (cxb + 1.5, cyb), 0.15); seg(board, BS, (cxb, cyb - 1.5), (cxb, cyb + 1.5), 0.15)
text(board, BS, "MAGSAFE RING 54/46 mm", cxb, cyb - 4.0, size=1.2, thick=0.18, mirror=True)
text(board, BS, "THIS SIDE FACES THE PHONE", cxb, cyb + 4.0, size=1.0, thick=0.15, mirror=True)
text(board, BS, "no parts on this side", cxb, cyb + 6.5, size=0.8, thick=0.12, mirror=True)
text(board, BS, TITLE + "  rev " + REV, cxb, 70.0, size=1.0, thick=0.15, mirror=True)

pcbnew.SaveBoard(PCB, board)
write_stackup(PCB)
print("saved", PCB, "| fanned GND pads:", len(fanned))
