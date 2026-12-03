"""Rev 2.5, step 4: silkscreen (after gnd_vias.py)."""
import pcbnew
from pcblib import OX, OY, P, mm, text
from design2 import PROJECT

PCB = "/home/claude/%s/%s.kicad_pcb" % (PROJECT, PROJECT)
b = pcbnew.LoadBoard(PCB)
for d in b.GetDrawings():
    if d.GetClass() != "PCB_TEXT":
        continue
    t = d.GetText()
    if "REV2.4" in t:
        d.SetText(t.replace("REV2.4", "REV2.5"))
    elif "rev 2.4" in t:
        d.SetText(t.replace("rev 2.4", "rev 2.5"))
# label for the display, same style as ./EARS, ./CHARGE, ./DBUG: up the free strip left of the LEDs
if not any(d.GetClass() == "PCB_TEXT" and d.GetText() == "./SPECTRUM" for d in b.GetDrawings()):
    text(b, pcbnew.F_SilkS, "./SPECTRUM", 52.4, 33.5, size=0.8, thick=0.13, angle=90)
# U16's unused pins carry the schematic's "unconnected-(...)" net names, like U15's
NC_NAMES = {"1": "NC", "11": "SW9", "13": "SW10", "14": "SW11", "15": "SW12", "27": "CS11", "28": "CS12",
            "30": "CS13", "31": "CS14", "32": "CS15", "33": "CS16", "36": "NC", "40": "SYNC", "45": "~{INTB}"}
for pad in b.FindFootprintByReference("U16").Pads():
    nm = NC_NAMES.get(pad.GetNumber())
    if nm:
        n = "unconnected-(U16-%s-Pad%s)" % (nm, pad.GetNumber())
        ni = b.FindNet(n)
        if ni is None:
            ni = pcbnew.NETINFO_ITEM(b, n)
            b.Add(ni)
        pad.SetNet(ni)
# GND stitching between the straight key lanes, so the pour between them stays connected
from pcblib import via
have = {(round(pcbnew.ToMM(t.GetPosition().x) - OX, 2), round(pcbnew.ToMM(t.GetPosition().y) - OY, 2))
        for t in b.GetTracks() if t.GetClass() == "PCB_VIA"}
for x in (44.7, 46.1, 47.5, 48.9):
    for y in (31.0, 36.0):
        if all((x - hx) ** 2 + (y - hy) ** 2 > 1.0 for hx, hy in have):
            via(b, b.FindNet("GND"), (x, y), 0.5, 0.25)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())          # the board is saved with fresh pours
pcbnew.SaveBoard(PCB, b)
print("silk + NC nets + zone fill done")

# 3D models of the new footprints: local STEP copies like the rest of the board (KiCad's
# kicad-packages3D; the QFN-48 body is the EP4.3 variant, same 6 x 6 x 0.9 mm package)
import re
txt = open(PCB).read()
for lib, name in (("LED_SMD", "LED_0402_1005Metric"), ("Package_DFN_QFN", "QFN-48-1EP_6x6mm_P0.4mm_EP4.2x4.2mm"),
                  ("Resistor_SMD", "R_0603_1608Metric"), ("Capacitor_SMD", "C_0402_1005Metric"),
                  ("Capacitor_SMD", "C_0805_2012Metric"), ("Resistor_SMD", "R_0402_1005Metric")):
    txt = re.sub(r'\(model "\$\{KICAD[67]_3DMODEL_DIR\}/%s\.3dshapes/%s\.wrl"' % (lib, re.escape(name)),
                 '(model "${KIPRJMOD}/magsafe_hifi_dac.3dshapes/%s.step"' % name, txt)
open(PCB, "w").write(txt)
print("3D model paths:", sorted(set(re.findall(r'\(model "([^"]+)"', txt)))[:3], "...")
