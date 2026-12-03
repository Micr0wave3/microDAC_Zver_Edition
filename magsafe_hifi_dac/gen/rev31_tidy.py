"""Rev 3.1: tidy the copper KiCad's DRC calls dangling: vias joined on one layer only and short
track stubs with a free end (leftovers of the rip-ups). Repeats until DRC finds none it may remove.
python3 rev31_tidy.py BOARD"""
import sys, re, shutil
import pcbnew
from rev31lib import PRO

PCB = sys.argv[1]
L = pcbnew.ToMM
for it in range(6):
    shutil.copy(PRO, "/tmp/r31_tidy.kicad_pro")
    shutil.copy(PRO, PCB.replace(".kicad_pcb", ".kicad_pro"))
    b = pcbnew.LoadBoard(PCB)
    pcbnew.SaveBoard("/tmp/r31_tidy.kicad_pcb", b)
    db = pcbnew.LoadBoard("/tmp/r31_tidy.kicad_pcb")
    pcbnew.ZONE_FILLER(db).Fill(db.Zones())
    pcbnew.WriteDRCReport(db, "/tmp/r31_tidy.rpt", pcbnew.EDA_UNITS_MILLIMETRES, False)
    txt = open("/tmp/r31_tidy.rpt").read()
    vias = re.findall(r"^\[via_dangling\]:.*\n(?:    .*\n)*?    @\(([\d.]+) mm, ([\d.]+) mm\): Via \[([^\]]*)\]", txt, re.M)
    trks = re.findall(r"^\[track_dangling\]:.*\n(?:    .*\n)*?    @\(([\d.]+) mm, ([\d.]+) mm\): Track \[([^\]]*)\] on \S+, length ([\d.]+) mm", txt, re.M)
    n = 0
    for t in list(b.GetTracks()):
        p = (L(t.GetPosition().x), L(t.GetPosition().y))
        if t.GetClass() == "PCB_VIA":
            if any(net == t.GetNetname() and net != "GND" and abs(float(x) - p[0]) < 0.002 and abs(float(y) - p[1]) < 0.002
                   for x, y, net in vias):
                b.Delete(t); n += 1
        else:
            for x, y, net, ln in trks:
                if net == t.GetNetname() and float(ln) < float(__import__("os").environ.get("TIDY_MAX", "0.6")) and abs(L(t.GetLength()) - float(ln)) < 0.002:
                    s, e = t.GetStart(), t.GetEnd()
                    if any(abs(float(x) - L(q.x)) < 0.002 and abs(float(y) - L(q.y)) < 0.002 for q in (s, e)):
                        b.Delete(t); n += 1
                        break
    pcbnew.SaveBoard(PCB, b)
    shutil.copy(PRO, PCB.replace(".kicad_pcb", ".kicad_pro"))
    print("round", it, "removed", n)
    if not n:
        break
