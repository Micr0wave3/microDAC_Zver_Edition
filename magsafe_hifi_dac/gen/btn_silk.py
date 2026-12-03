"""Rev 2.3, step 6: front silkscreen.

- the old generated title lines sat where the buttons now are: removed
- the owner's own front text (from the screenshot of their copy) is recreated, rev bumped to 2.3,
  each line fitted to the box it had there
- connector labels in the owner's ./style
- button icons: + above vol+, - below vol-, |<< left of prev, >>| right of next
- back title line: rev 2.3"""
import pcbnew
from pcblib import OX, OY, P, mm, text
from design2 import REV
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM
FS, BS = pcbnew.F_SilkS, pcbnew.B_SilkS

OLD_FRONT = ("HI-FI USB-C DAC", "TO PHONE", "XTAG", "PHONES")
labels = {}
for d in list(b.GetDrawings()):
    if d.GetClass() != "PCB_TEXT":
        continue
    t = d.GetText()
    if d.GetLayer() == FS and (t in OLD_FRONT or t.startswith("XMOS XU316")):
        labels[t] = (L(d.GetPosition().x) - OX, L(d.GetPosition().y) - OY)
        b.Delete(d)
    elif d.GetLayer() == BS and " rev " in t:
        d.SetText(t.rsplit(" rev ", 1)[0] + " rev " + REV)


def fitted(s, x0, y0, x1, y1):
    """Left/top aligned text whose ink fills the box x0..x1, y0..y1 (board mm), as on the owner's copy."""
    tx = text(b, FS, s, x0, y0, size=1.0, thick=0.15, just="left")
    tx.SetVertJustify(pcbnew.GR_TEXT_V_ALIGN_TOP)
    for _ in range(5):
        bb = tx.GetEffectiveTextShape().BBox()
        sx = L(tx.GetTextSize().x) * (x1 - x0) / L(bb.GetWidth())
        sy = L(tx.GetTextSize().y) * (y1 - y0) / L(bb.GetHeight())
        tx.SetTextSize(pcbnew.VECTOR2I(mm(sx), mm(sy)))
        tx.SetTextThickness(mm(max(0.15, round(min(sx, sy) * 0.15, 3))))
        bb = tx.GetEffectiveTextShape().BBox()
        tx.Move(pcbnew.VECTOR2I(mm(x0 + OX) - bb.GetX(), mm(y0 + OY) - bb.GetY()))
    bb = tx.GetEffectiveTextShape().BBox()
    return ("%.2f x %.2f" % (L(tx.GetTextSize().x), L(tx.GetTextSize().y)),
            [round(L(v), 2) for v in (bb.GetX() - mm(OX), bb.GetY() - mm(OY), bb.GetRight() - mm(OX), bb.GetBottom() - mm(OY))])

made = [fitted("parakhnevichDesign", 7.8, 7.7, 37.0, 10.1),
        fitted("XMOS XU316//CS43131//REV" + REV, 8.5, 10.7, 32.0, 12.0),
        fitted("thatOneOverkillDACprojectICantName", 10.0, 12.6, 43.0, 14.2)]

for old, new, size in (("PHONES", "./EARS", 0.9), ("XTAG", "./DBUG", 0.8), ("TO PHONE", "./INTERFACE", 0.8)):
    x, y = labels[old]
    text(b, FS, new, x, y, size=size, thick=0.14 if size > 0.85 else 0.13)


def fill(pts):
    s = pcbnew.PCB_SHAPE(b); s.SetShape(pcbnew.SHAPE_T_POLY); s.SetLayer(FS)
    s.SetPolyPoints([P(x, y) for x, y in pts]); s.SetFilled(True); s.SetWidth(mm(0.05))
    b.Add(s)


def bar(cx, cy, w, h):
    fill([(cx - w / 2, cy - h / 2), (cx + w / 2, cy - h / 2), (cx + w / 2, cy + h / 2), (cx - w / 2, cy + h / 2)])


def tri(tip_x, cy, w, h, right):
    base = tip_x - w if right else tip_x + w
    fill([(tip_x, cy), (base, cy - h / 2), (base, cy + h / 2)])


sw = {r: (L(b.FindFootprintByReference(r).GetPosition().x) - OX, L(b.FindFootprintByReference(r).GetPosition().y) - OY)
      for r in ("SW1", "SW2", "SW3", "SW4", "SW5")}
x, y = sw["SW1"]; bar(x, y - 3.15, 1.6, 0.32); bar(x, y - 3.15, 0.32, 1.6)                 # vol+
x, y = sw["SW2"]; bar(x, y + 3.15, 1.6, 0.32)                                              # vol-
x, y = sw["SW4"]; bar(x - 4.75, y, 0.25, 1.4); tri(x - 4.55, y, 0.75, 1.4, False); tri(x - 3.8, y, 0.75, 1.4, False)  # |<< prev
x, y = sw["SW5"]; bar(x + 4.75, y, 0.25, 1.4); tri(x + 4.55, y, 0.75, 1.4, True); tri(x + 3.8, y, 0.75, 1.4, True)    # >>| next
pcbnew.SaveBoard(PCB, b)
print("removed:", list(labels))
for m in made:
    print("text size %s mm, ink box %s" % (m[0], m[1]))
