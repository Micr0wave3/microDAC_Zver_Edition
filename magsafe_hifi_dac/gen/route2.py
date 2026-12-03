"""Export DSN -> Freerouting -> import SES -> fill zones -> DRC."""
import sys, os, subprocess, re
import pcbnew
import sexp
from sexp import find, find1
from pcblib import OX, OY, mm

PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
WORK = "/tmp/fr"
passes = int(sys.argv[1]) if len(sys.argv) > 1 else 40

board = pcbnew.LoadBoard(PCB)
# drop any previous unlocked routing
for t in list(board.GetTracks()):
    if not t.IsLocked():
        board.Remove(t)
dsn, ses = WORK + "/board.dsn", WORK + "/board.ses"
assert pcbnew.ExportSpecctraDSN(board, dsn)
runs =int(sys.argv[2]) if len(sys.argv) > 2 else 6
import math, shutil
def score(path):
    S = sexp.parse(open(path).read())
    rt = find1(S, "routes"); rs = find1(rt, "resolution")
    sc = {"um": 1e-3, "mm": 1.0}[str(rs[1])] / float(rs[2])
    tot = bot = 0.0; nv = 0
    for n in find(find1(rt, "network_out"), "net"):
        if n[1] == "GND":
            continue
        for w in find(n, "wire"):
            pth = find1(w, "path"); c = [float(v) * sc for v in pth[3:]]
            ln = sum(math.dist(c[i:i + 2], c[i + 2:i + 4]) for i in range(0, len(c) - 2, 2))
            tot += ln
            if str(pth[1]) == "B.Cu":
                bot += ln
        nv += len(find(n, "via"))
    return 3 * bot + 2 * nv + 0.1 * tot, round(bot, 1), nv, round(tot, 1)
best = None
if os.path.exists(WORK + "/best.ses"):
    os.remove(WORK + "/best.ses")
for i in range(runs):
    if os.path.exists(ses):
        os.remove(ses)
    try:
      r = subprocess.run(["java", "-Djava.awt.headless=true", "-jar", WORK + "/fr-2.1.0.jar", "-de", dsn, "-do", ses,
                        "-mp", str(passes), "-inc", "GND", "--gui.enabled=false", "--api_server.enabled=false",
                        "--usage_and_diagnostic_data.disable_analytics=true", "--feature_flags.save_jobs=false"],
                       capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired:
        subprocess.run(["pkill", "-f", "fr-2.1.0.jar"])
        print("run", i, "timed out"); continue
    if not os.path.exists(ses):
        print("run", i, "failed"); continue
    sc = score(ses)
    print("run", i, "score", round(sc[0], 1), "bottom mm", sc[1], "vias", sc[2], "total mm", sc[3])
    if best is None or sc[0] < best[0]:
        best = sc; shutil.copy(ses, WORK + "/best.ses")
ses = WORK + "/best.ses"
print("best", best)
S = sexp.parse(open(ses).read())
routes = find1(S, "routes")
res = find1(routes, "resolution")
unit, val = str(res[1]), float(res[2])
scale = {"um": 1e-3, "mm": 1.0, "mil": 0.0254, "inch": 25.4}[unit] / val  # -> mm

existing = set()
for t in board.GetTracks():
    if t.GetClass() == "PCB_TRACK":
        a, b = t.GetStart(), t.GetEnd()
        existing.add((t.GetNetname(), a.x, a.y, b.x, b.y)); existing.add((t.GetNetname(), b.x, b.y, a.x, a.y))
    else:
        existing.add((t.GetNetname(), t.GetPosition().x, t.GetPosition().y))

def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x) * scale), mm(-float(y) * scale))

layers = {"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu}
added_t = added_v = 0
for n in find(find1(routes, "network_out"), "net"):
    name = n[1]
    if name == "GND":
        continue
    net = board.FindNet(name)
    for w in find(n, "wire"):
        path = find1(w, "path")
        layer, width = str(path[1]), float(path[2]) * scale
        coords = path[3:]
        pts = [P(coords[i], coords[i + 1]) for i in range(0, len(coords), 2)]
        for a, b in zip(pts, pts[1:]):
            if (name, a.x, a.y, b.x, b.y) in existing or (a.x == b.x and a.y == b.y):
                continue
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(a); t.SetEnd(b); t.SetLayer(layers[layer]); t.SetWidth(mm(round(width, 3))); t.SetNet(net)
            board.Add(t); added_t += 1
    for v in find(n, "via"):
        p = P(v[2], v[3])
        if (name, p.x, p.y) in existing:
            continue
        vv = pcbnew.PCB_VIA(board)
        vv.SetPosition(p); vv.SetViaType(pcbnew.VIATYPE_THROUGH); vv.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
        m_ = re.search(r"(\d+):(\d+)_um", v[1])
        d, dr = (int(m_.group(1)) / 1000, int(m_.group(2)) / 1000) if m_ else (0.6, 0.3)
        vv.SetWidth(mm(d)); vv.SetDrill(mm(dr)); vv.SetNet(net)
        board.Add(vv); added_v += 1
print("imported tracks", added_t, "vias", added_v)
pcbnew.SaveBoard(PCB, board)
