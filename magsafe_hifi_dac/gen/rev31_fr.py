"""Rev 3.1: Freerouting for every connection still open (all nets but GND, which the planes and
pours carry). Everything already on the board is locked first, so the autorouter only adds copper.
FR_PCB=board python3 rev31_fr.py [passes] [ignore-classes]"""
import sys, os, subprocess, shutil
import pcbnew

PCB = os.environ.get("FR_PCB", "/tmp/r31_e.kicad_pcb")
WORK = "/tmp/fr"
passes = sys.argv[1] if len(sys.argv) > 1 else "40"
ignore = sys.argv[2] if len(sys.argv) > 2 else "GND"
b = pcbnew.LoadBoard(PCB)
for t in b.GetTracks():
    t.SetLocked(True)
pcbnew.SaveBoard(PCB, b)
tmp = pcbnew.LoadBoard(PCB)
for z in list(tmp.Zones()):
    if not z.GetIsRuleArea() or z.GetZoneName() == "PLANES_NO_TRACKS":
        tmp.Remove(z)
tmp.SetCopperLayerCount(2)
dsn, ses = WORK + "/r31.dsn", WORK + "/r31.ses"
assert pcbnew.ExportSpecctraDSN(tmp, dsn)
if os.path.exists(ses):
    os.remove(ses)
cmd = ["xvfb-run", "-a", "java", "-jar", WORK + "/fr-1.9.0.jar", "-de", dsn, "-do", ses, "-mp", passes, "-inc", ignore]
r = subprocess.run(cmd, capture_output=True, text=True, timeout=3000)
open(WORK + "/r31_log.txt", "w").write(r.stdout + r.stderr)
print("freerouting done:", os.path.exists(ses))
if os.path.exists(ses):
    env = dict(os.environ, FR_PCB=PCB)
    subprocess.run(["python3", os.path.join(os.path.dirname(os.path.abspath(__file__)), "rev31_sesimport.py"), ses, "ALL"],
                   env=env)
