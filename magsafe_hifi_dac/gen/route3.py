"""Autoroute the signal nets on the outer layers.

The inner layers are reserved for planes (In1 solid GND, In2 GND + 0.9 V core pour), so the
routing problem handed to Freerouting is a two-layer copy of the board with the pours removed;
GND and the 0.9 V core are already connected by locked fan-out vias into the planes.
"""
import sys, os, subprocess, shutil, math
import pcbnew
import sexp
from sexp import find, find1
from ses_import import import_ses

PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
WORK = "/tmp/fr"
os.makedirs(WORK, exist_ok=True)
jar = sys.argv[1] if len(sys.argv) > 1 else "fr-1.9.0.jar"
passes = sys.argv[2] if len(sys.argv) > 2 else "20"
runs = int(sys.argv[3]) if len(sys.argv) > 3 else 1
timeout = int(sys.argv[4]) if len(sys.argv) > 4 else 900
keep = len(sys.argv) > 5 and sys.argv[5] == "keep"     # continue from the routing already on the board

board = pcbnew.LoadBoard(PCB)
if not keep:
    for t in list(board.GetTracks()):
        if not t.IsLocked():
            board.Remove(t)
    pcbnew.SaveBoard(PCB, board)

tmp = pcbnew.LoadBoard(PCB)
for z in list(tmp.Zones()):
    if not z.GetIsRuleArea():
        tmp.Remove(z)
    elif z.GetZoneName() == "PLANES_NO_TRACKS":
        tmp.Remove(z)
tmp.SetCopperLayerCount(2)
dsn, ses = WORK + "/r3.dsn", WORK + "/r3.ses"
assert pcbnew.ExportSpecctraDSN(tmp, dsn)


def score(path):
    S = sexp.parse(open(path).read())
    rt = find1(S, "routes"); rs = find1(rt, "resolution")
    sc = {"um": 1e-3, "mm": 1.0}[str(rs[1])] / float(rs[2])
    tot = 0.0; nv = 0
    for n in find(find1(rt, "network_out"), "net"):
        for w in find(n, "wire"):
            pth = find1(w, "path"); c = [float(v) * sc for v in pth[3:]]
            tot += sum(math.dist(c[i:i + 2], c[i + 2:i + 4]) for i in range(0, len(c) - 2, 2))
        nv += len(find(n, "via"))
    return round(tot, 1), nv


best = None
for i in range(runs):
    if os.path.exists(ses):
        os.remove(ses)
    cmd = ["xvfb-run", "-a", "java", "-jar", WORK + "/" + jar, "-de", dsn, "-do", ses, "-mp", passes,
           "-inc", "GND,Core"]
    if "2.1" in jar:
        cmd = ["java", "-Djava.awt.headless=true", "-jar", WORK + "/" + jar, "-de", dsn, "-do", ses, "-mp", passes,
               "-inc", "GND,Core", "--gui.enabled=false", "--api_server.enabled=false",
               "--usage_and_diagnostic_data.disable_analytics=true", "--feature_flags.save_jobs=false"]
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        open(WORK + "/r3_log%d.txt" % i, "w").write(r.stdout + r.stderr)
    except subprocess.TimeoutExpired:
        subprocess.run(["pkill", "-f", jar])
        print("run", i, "timed out")
    if not os.path.exists(ses):
        print("run", i, "no output"); continue
    sc = score(ses)
    print("run", i, "length mm / vias", sc)
    shutil.copy(ses, WORK + "/r3_run%d.ses" % i)
    if best is None:
        best = (sc, WORK + "/r3_run%d.ses" % i)

if best:
    # import in a fresh process: the two-layer copy above leaves pcbnew in a state that breaks LoadBoard
    subprocess.run(["python3", os.path.join(os.path.dirname(os.path.abspath(__file__)), "import_ses_cli.py"), best[1]] + (["replace"] if keep else []))
