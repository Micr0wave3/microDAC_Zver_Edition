"""Rev 2.4, step 6: silkscreen labels and small zone-connection fixes (after gnd_vias.py)."""
import pcbnew
from pcblib import OX, OY, P, mm, text
from design2 import PROJECT

PCB = "/home/claude/%s/%s.kicad_pcb" % (PROJECT, PROJECT)
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM

# pads hemmed in by tracks get a solid zone connection (they also have their own via or stub)
for ref, num in (("U14", "16"), ("C75", "2"), ("R36", "2")):
    for p in b.FindFootprintByReference(ref).Pads():
        if p.GetNumber() == num:
            p.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

for d in b.GetDrawings():
    if d.GetClass() != "PCB_TEXT":
        continue
    t = d.GetText()
    if t == "./EARS":                      # the SJ-3524's tip-switch pad now sits where it was
        d.SetPosition(P(6.0, 38.75))
    elif "REV2.3" in t:
        d.SetText(t.replace("REV2.3", "REV2.4"))
    elif "rev 2.3" in t:
        d.SetText(t.replace("rev 2.3", "rev 2.4"))
# label for the new charger port, same style as ./INTERFACE (J1) and ./DBUG (J3)
if not any(d.GetClass() == "PCB_TEXT" and d.GetText() == "./CHARGE" for d in b.GetDrawings()):
    text(b, pcbnew.F_SilkS, "./CHARGE", 18.0, 82.25, size=0.8, thick=0.13)

pcbnew.SaveBoard(PCB, b)
print("silk + zone connection fixes done")
