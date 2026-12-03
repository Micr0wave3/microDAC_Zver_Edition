"""Rev 3.1: a second Freerouting run for the last open connections, this time allowed to rip up and
re-lay the signal copper in the crowded boxes round the DAC and the XMOS.

Locked (Freerouting keeps them): every power, plane, display-matrix, headphone and USB line, and all
signal copper outside the boxes. Unlocked: Freerouting's own earlier lines and the signal lines inside
the boxes. Afterwards every unlocked line and via is replaced by what Freerouting returns.
FR_PCB=board python3 rev31_fr2.py [passes]"""
import sys, os, subprocess
import pcbnew
from pcblib import mm

PCB = os.environ.get("FR_PCB", "/tmp/r31_h.kicad_pcb")
WORK = "/tmp/fr"
passes = sys.argv[1] if len(sys.argv) > 1 else "30"
IMPORT_ONLY = passes == "import"
BOXES = [tuple(float(v) for v in os.environ.get("FR_BOX", "10,30,45,82").split(","))]
KEEP = {"/HP_L", "/HP_R", "/USB_DP", "/USB_DM", "GND"}
L = pcbnew.ToMM
b = pcbnew.LoadBoard(PCB)
power = {n for n, nc in ((str(k), v.GetNetClassName()) for k, v in b.GetNetsByName().items())
         if nc in ("Power", "GND")} | {"/VBUS_PHONE", "/VBUS_CHG", "/+0V9", "/LED_5V"}


def inbox(t):
    pts = [t.GetPosition()] if t.GetClass() == "PCB_VIA" else [t.GetStart(), t.GetEnd()]
    return all(any(x0 <= L(p.x) - 100 <= x1 and y0 <= L(p.y) - 50 <= y1 for x0, y0, x1, y1 in BOXES) for p in pts)


def fixed(t):
    n = t.GetNetname()
    if n in KEEP or n in power or n.startswith("/SPEC_"):
        return True
    if not t.IsLocked():
        return False
    return not inbox(t)


nfree = 0
for t in ([] if IMPORT_ONLY else b.GetTracks()):
    f = fixed(t)
    t.SetLocked(f)
    nfree += not f
print("free items:", nfree)
if not IMPORT_ONLY:
    pcbnew.SaveBoard(PCB, b)
dsn, ses = WORK + "/r31b.dsn", WORK + "/r31b.ses"
if IMPORT_ONLY:
    pass
else:
  tmp = pcbnew.LoadBoard(PCB)
  for z in list(tmp.Zones()):
      if not z.GetIsRuleArea() or z.GetZoneName() == "PLANES_NO_TRACKS":
          tmp.Remove(z)
  tmp.SetCopperLayerCount(2)
  assert pcbnew.ExportSpecctraDSN(tmp, dsn)
  if os.path.exists(ses):
      os.remove(ses)
  cmd = ["xvfb-run", "-a", "java", "-jar", WORK + "/fr-1.9.0.jar", "-de", dsn, "-do", ses, "-mp", passes, "-inc", "GND"]
  r = subprocess.run(cmd, capture_output=True, text=True, timeout=3300)
  open(WORK + "/r31b_log.txt", "w").write(r.stdout + r.stderr)
  print("freerouting done:", os.path.exists(ses))
  if not os.path.exists(ses):
      sys.exit(1)
  # import in a fresh process (a second LoadBoard here comes back as a bare SWIG object)
  sys.exit(subprocess.run(["python3", os.path.abspath(__file__), "import"], env=os.environ).returncode)

# import: drop every unlocked item, then add the session's copper that doesn't duplicate a locked one
import sexp
from sexp import find, find1
b = pcbnew.LoadBoard(PCB)
gone = 0
for t in list(b.GetTracks()):
    if not t.IsLocked():
        b.Delete(t); gone += 1
old = []
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        old.append(("v", t.GetNetname(), L(t.GetPosition().x), L(t.GetPosition().y)))
    else:
        old.append(("t", t.GetNetname(), L(t.GetStart().x), L(t.GetStart().y), L(t.GetEnd().x), L(t.GetEnd().y), t.GetLayer()))


def dup_seg(net, x1, y1, x2, y2, lay):
    for o in old:
        if o[0] == "t" and o[1] == net and o[6] == lay and (
                (abs(o[2] - x1) < .005 and abs(o[3] - y1) < .005 and abs(o[4] - x2) < .005 and abs(o[5] - y2) < .005)
                or (abs(o[2] - x2) < .005 and abs(o[3] - y2) < .005 and abs(o[4] - x1) < .005 and abs(o[5] - y1) < .005)):
            return True
    return False


S = sexp.parse(open(ses).read())
routes = find1(S, "routes"); res = find1(routes, "resolution")
scale = {"um": 1e-3, "mm": 1.0, "mil": 0.0254, "inch": 25.4}[str(res[1])] / float(res[2])
lay_of = {"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu}
nt = nv = 0
for n in find(find1(routes, "network_out"), "net"):
    name = str(n[1])
    if name == "GND":
        continue
    net = b.FindNet(name)
    for w in find(n, "wire"):
        pth = find1(w, "path")
        lay, width = lay_of[str(pth[1])], float(pth[2]) * scale
        c = [float(v) * scale for v in pth[3:]]
        pts = [(c[i], -c[i + 1]) for i in range(0, len(c) - 1, 2)]
        for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
            if dup_seg(name, x1, y1, x2, y2, lay) or (abs(x1 - x2) < 1e-6 and abs(y1 - y2) < 1e-6):
                continue
            t = pcbnew.PCB_TRACK(b)
            t.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1))); t.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
            t.SetLayer(lay); t.SetWidth(mm(width)); t.SetNet(net); b.Add(t); nt += 1
    for v in find(n, "via"):
        x, y = float(v[2]) * scale, -float(v[3]) * scale
        if any(o[0] == "v" and o[1] == name and abs(o[2] - x) < .005 and abs(o[3] - y) < .005 for o in old):
            continue
        vv = pcbnew.PCB_VIA(b)
        vv.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y))); vv.SetViaType(pcbnew.VIATYPE_THROUGH)
        vv.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); vv.SetWidth(mm(0.5)); vv.SetDrill(mm(0.25)); vv.SetNet(net)
        b.Add(vv); nv += 1
pcbnew.SaveBoard(PCB, b)
print("replaced", gone, "free items by", nt, "tracks and", nv, "vias")
