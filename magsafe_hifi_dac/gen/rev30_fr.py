"""Rev 3.0, step G: Freerouting for the last connections the maze router can't untangle (the mic ADC's
I2C taps across the DAC's bottom-side bundle). Everything already routed is locked first, so the
autorouter only adds copper. python3 rev30_fr.py [jar] [passes]"""
import sys, os, subprocess, shutil
import pcbnew
from rev30lib import Board, F, B

PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
WORK = "/tmp/fr"
jar = sys.argv[1] if len(sys.argv) > 1 else "fr-1.9.0.jar"
passes = sys.argv[2] if len(sys.argv) > 2 else "30"

bd = Board(PCB)
b = bd.b
# drop the maze router's zig-zag for U17's SCL (5 vias) so both I2C lines are routed together
box = (20.7, 55.9, 27.65, 60.45)
inb = lambda q: box[0] <= q[0] <= box[2] and box[1] <= q[1] <= box[3]
gone = 0
for t in list(b.GetTracks()):
    if t.GetNetname() != "/I2C_SCL":
        continue
    if t.GetClass() == "PCB_VIA":
        if inb(bd.pt(t.GetPosition())):
            b.Delete(t); gone += 1
    elif inb(bd.pt(t.GetStart())) and inb(bd.pt(t.GetEnd())):
        b.Delete(t); gone += 1

for t in b.GetTracks():
    t.SetLocked(True)
bd.save()
print("removed", gone, "SCL items; all copper locked")

tmp = pcbnew.LoadBoard(PCB)
for z in list(tmp.Zones()):
    if not z.GetIsRuleArea() or z.GetZoneName() == "PLANES_NO_TRACKS":
        tmp.Remove(z)
tmp.SetCopperLayerCount(2)
dsn, ses = WORK + "/r30.dsn", WORK + "/r30.ses"
assert pcbnew.ExportSpecctraDSN(tmp, dsn)
if os.path.exists(ses):
    os.remove(ses)
cmd = ["xvfb-run", "-a", "java", "-jar", WORK + "/" + jar, "-de", dsn, "-do", ses, "-mp", passes, "-inc", "GND,Core"]
r = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
open(WORK + "/r30_log.txt", "w").write(r.stdout + r.stderr)
print("freerouting done:", os.path.exists(ses))
if os.path.exists(ses):     # import in a fresh process (the two-layer copy breaks LoadBoard here)
    subprocess.run(["python3", os.path.join(os.path.dirname(os.path.abspath(__file__)), "rev30_sesimport.py"), ses]
                   + sys.argv[3:4])
