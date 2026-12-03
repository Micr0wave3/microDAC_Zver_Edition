"""Helpers around the KiCad 7 pcbnew API."""
import pcbnew, math, uuid

OX, OY = 100.0, 50.0          # board origin offset on the KiCad page (mm)
BW, BH, BR = 64.0, 95.0, 6.0  # board width, height, corner radius (Apple MagSafe Wallet ~64.2 x 94.9 mm)
# bottom-left cut-out for the headphone plug (9 mm diameter, 35 mm long): x 0..NW, y NT..BH
NW, NT, NR = 12.0, 57.0, 1.0  # notch width, notch top edge, radius of its three corners
FPLIB = "/usr/share/kicad/footprints/"

def P(x, y):
    """local mm -> KiCad internal point"""
    return pcbnew.VECTOR2I(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y))

def L(v):
    """KiCad point -> local mm tuple"""
    return (round(pcbnew.ToMM(v.x) - OX, 4), round(pcbnew.ToMM(v.y) - OY, 4))

def mm(v):
    return pcbnew.FromMM(v)

def seg(board, layer, a, b, w=0.1):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(P(*a)); s.SetEnd(P(*b))
    s.SetLayer(layer); s.SetWidth(mm(w))
    board.Add(s)
    return s

def arc(board, layer, center, start, angle_deg, w=0.1):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_ARC)
    s.SetCenter(P(*center))
    s.SetStart(P(*start))
    s.SetArcAngleAndEnd(pcbnew.EDA_ANGLE(angle_deg, pcbnew.DEGREES_T), True)
    s.SetLayer(layer); s.SetWidth(mm(w))
    board.Add(s)
    return s

def circle(board, layer, c, r, w=0.15):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_CIRCLE)
    s.SetCenter(P(*c))
    s.SetEnd(P(c[0] + r, c[1]))
    s.SetLayer(layer); s.SetWidth(mm(w))
    board.Add(s)
    return s

def text(board, layer, t, x, y, size=1.0, thick=0.15, mirror=False, angle=0, just=None):
    tx = pcbnew.PCB_TEXT(board)
    tx.SetText(t)
    tx.SetPosition(P(x, y))
    tx.SetLayer(layer)
    tx.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
    tx.SetTextThickness(mm(thick))
    if mirror:
        tx.SetMirrored(True)
    if angle:
        tx.SetTextAngle(pcbnew.EDA_ANGLE(angle, pcbnew.DEGREES_T))
    if just == "left":
        tx.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)
    board.Add(tx)
    return tx

def outline(board):
    """Edge.Cuts: 64 x 95 mm rounded rectangle with the headphone-plug notch at bottom left."""
    e = pcbnew.Edge_Cuts
    r, q = BR, NR
    seg(board, e, (r, 0), (BW - r, 0))
    arc(board, e, (BW - r, r), (BW - r, 0), 90)
    seg(board, e, (BW, r), (BW, BH - r))
    arc(board, e, (BW - r, BH - r), (BW, BH - r), 90)
    seg(board, e, (BW - r, BH), (NW + q, BH))
    arc(board, e, (NW + q, BH - q), (NW + q, BH), 90)       # outer corner, notch / bottom edge
    seg(board, e, (NW, BH - q), (NW, NT + q))
    arc(board, e, (NW - q, NT + q), (NW, NT + q), -90)      # inner corner (mill radius)
    seg(board, e, (NW - q, NT), (q, NT))
    arc(board, e, (q, NT - q), (q, NT), 90)                 # outer corner, notch / left edge
    seg(board, e, (0, NT - q), (0, r))
    arc(board, e, (r, r), (0, r), 90)

def board_polygon(inset=0.0):
    """shapely polygon of the board outline (local mm), optionally inset."""
    from shapely.geometry import Polygon, box
    n = 16
    pts = []
    corners = [((BW - BR, BR), -90, 0), ((BW - BR, BH - BR), 0, 90), ((BR, BH - BR), 90, 180), ((BR, BR), 180, 270)]
    for (cx, cy), a0, a1 in corners:
        for i in range(n + 1):
            a = math.radians(a0 + (a1 - a0) * i / n)
            pts.append((cx + BR * math.cos(a), cy + BR * math.sin(a)))
    poly = Polygon(pts).difference(box(-1.0, NT, NW, BH + 1.0))
    poly = poly.buffer(-NR, resolution=16).buffer(NR, resolution=16)     # round the notch's outer corners
    poly = poly.buffer(NR, resolution=16).buffer(-NR, resolution=16)     # and its inner corner
    if inset:
        poly = poly.buffer(-inset, resolution=16)
    return poly

def rounded_rect_poly(inset, n=8):
    """polygon points (local mm) of the board outline (with the notch) inset by `inset`."""
    return [(round(x, 4), round(y, 4)) for x, y in list(board_polygon(inset).exterior.coords)[:-1]]

def zone(board, net, layer, pts, clearance=0.25, min_w=0.2, priority=0, name=""):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(net)
    ol = z.Outline()
    ol.NewOutline()
    for (x, y) in pts:
        ol.Append(mm(OX + x), mm(OY + y))
    z.SetLocalClearance(mm(clearance))
    z.SetMinThickness(mm(min_w))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetThermalReliefGap(mm(0.3))
    z.SetThermalReliefSpokeWidth(mm(0.35))
    z.SetAssignedPriority(priority)
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    if name:
        z.SetZoneName(name)
    board.Add(z)
    return z

def track(board, net, layer, a, b, w):
    t = pcbnew.PCB_TRACK(board)
    t.SetStart(P(*a)); t.SetEnd(P(*b))
    t.SetLayer(layer); t.SetWidth(mm(w)); t.SetNet(net)
    board.Add(t)
    return t

def via(board, net, at, d=0.6, drill=0.3):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(P(*at))
    v.SetViaType(pcbnew.VIATYPE_THROUGH)
    v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
    v.SetWidth(mm(d)); v.SetDrill(mm(drill))
    v.SetNet(net)
    board.Add(v)
    return v


# JLC04161H-7628 (JLCPCB 4-layer 1.6 mm, impedance-calculator values). KiCad 7's Python API
# can't build a stack-up, so it is written into the saved file; KiCad keeps it on later saves.
STACKUP = """    (stackup
      (layer "F.SilkS" (type "Top Silk Screen"))
      (layer "F.Paste" (type "Top Solder Paste"))
      (layer "F.Mask" (type "Top Solder Mask") (thickness 0.01))
      (layer "F.Cu" (type "copper") (thickness 0.035))
      (layer "dielectric 1" (type "prepreg") (thickness 0.2104) (material "7628") (epsilon_r 4.4) (loss_tangent 0.02))
      (layer "In1.Cu" (type "copper") (thickness 0.0152))
      (layer "dielectric 2" (type "core") (thickness 1.065) (material "FR4") (epsilon_r 4.6) (loss_tangent 0.02))
      (layer "In2.Cu" (type "copper") (thickness 0.0152))
      (layer "dielectric 3" (type "prepreg") (thickness 0.2104) (material "7628") (epsilon_r 4.4) (loss_tangent 0.02))
      (layer "B.Cu" (type "copper") (thickness 0.035))
      (layer "B.Mask" (type "Bottom Solder Mask") (thickness 0.01))
      (layer "B.Paste" (type "Bottom Solder Paste"))
      (layer "B.SilkS" (type "Bottom Silk Screen"))
      (copper_finish "ENIG")
      (dielectric_constraints no)
    )
"""


def write_stackup(path):
    """Insert the JLC 4-layer stack-up into a saved .kicad_pcb (no-op if it has one)."""
    s = open(path).read()
    if "(stackup" not in s:
        assert s.count("  (setup\n") == 1
        s = s.replace("  (setup\n", "  (setup\n" + STACKUP, 1)
        open(path, "w").write(s)
