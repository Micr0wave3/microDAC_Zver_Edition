"""Rev 3.1: maze-route every ratsnest line that is still open, shortest first (the maze router is
good at the short local hops a moved passive leaves). Lines it can't do are left for Freerouting.
MAZE_PCB=board python3 rev31_maze.py [max_len_mm] [skip-nets]"""
import os, sys, subprocess, math
import pcbnew
from pcblib import OX, OY

PCB = os.environ.get("MAZE_PCB", "/tmp/r31_e.kicad_pcb")
MAXLEN = float(sys.argv[1]) if len(sys.argv) > 1 else 12.0
SKIP = set(sys.argv[2].split(",")) if len(sys.argv) > 2 else {"GND"}
L = pcbnew.ToMM
WIDTH = {"/+0V9": 0.3, "/VBUS_PHONE": 0.4, "/VBUS_CHG": 0.4, "/VSYS": 0.4, "/+5V": 0.3, "/LED_5V": 0.3,
         "/+3V3_VP": 0.25, "/+1V8_D": 0.25, "/+3V3_USB": 0.25, "/+1V8_DAC": 0.25, "/+1V8_CLK": 0.2,
         "/+1V8_VCP": 0.25, "/PLL_AVDD": 0.2}


def edges(path):
    """open connections from KiCad's DRC (unconnected items: both ends with their positions)"""
    import re, shutil
    b = pcbnew.LoadBoard(path)
    shutil.copy("/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pro", "/tmp/r31_mz.kicad_pro")
    pcbnew.SaveBoard("/tmp/r31_mz.kicad_pcb", b)
    b = pcbnew.LoadBoard("/tmp/r31_mz.kicad_pcb")
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    pcbnew.WriteDRCReport(b, "/tmp/r31_mz.rpt", pcbnew.EDA_UNITS_MILLIMETRES, True)
    txt = open("/tmp/r31_mz.rpt").read()
    out = []
    for body in re.findall(r"^\[unconnected_items\]:.*\n((?:    .*\n)+)", txt, re.M):
        pts = re.findall(r"@\(([\d.]+) mm, ([\d.]+) mm\): (\w+[^\[]*)\[([^\]]*)\](.*)", body)
        if len(pts) != 2:
            continue
        (x1, y1, w1, n1, r1), (x2, y2, w2, n2, r2) = pts
        if n1 in SKIP or w1.startswith("Zone") or w2.startswith("Zone"):
            continue
        if os.environ.get("MAZE_ONLY") and n1 not in os.environ["MAZE_ONLY"].split(","):
            continue

        def lay(what, rest):
            if what.startswith(("PTH", "Via")):
                return None                     # any layer
            return 1 if "on B.Cu" in rest else 0
        a = (float(x1) - OX, float(y1) - OY); z = (float(x2) - OX, float(y2) - OY)
        out.append((math.dist(a, z), n1, a, z, lay(w1, r1), lay(w2, r2)))
    return sorted(out)


done = failed = 0
tried = set()
while True:
    todo = [e for e in edges(PCB) if e[0] <= MAXLEN and (e[1], e[2], e[3]) not in tried]
    if not todo:
        break
    d, name, a, z, la, lz = todo[0]
    tried.add((name, a, z))
    w = WIDTH.get(name, 0.15)
    cmd = ["python3", "maze.py", name, "@", "%.4f,%.4f" % a, "@", "%.4f,%.4f" % z, str(w)]
    env = dict(os.environ, MAZE_PCB=PCB)
    best = None
    combos = ["%d,%d" % (s_, g_) for s_ in ((la,) if la is not None else (0, 1))
              for g_ in ((lz,) if lz is not None else (0, 1))]
    for layers in combos:
        env["MAZE_LAYERS"] = layers
        r = subprocess.run(cmd, capture_output=True, text=True, env=env, cwd=os.path.dirname(os.path.abspath(__file__)))
        if "no path" not in (r.stdout + r.stderr).lower() and r.returncode == 0:
            best = layers
            break
    if best:
        done += 1
    else:
        failed += 1
        print("  open: %s %.1f mm %s -> %s" % (name, d, a, z))
print("maze: routed", done, "failed", failed)
