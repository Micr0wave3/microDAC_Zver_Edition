"""JLCPCB fabrication + assembly package: gerbers/drill zip, BOM and CPL in JLC's formats.

All three use the board's drill/place origin (bottom-left corner of the board), so the
placement file lines up with the gerbers. Rotation corrections follow the community
JLC rotation table (JLCKicadTools cpl_rotations_db.csv); JLC's placement preview is the
final check."""
import os, re, csv, shutil, subprocess, zipfile
from collections import OrderedDict
from design2 import PARTS, PROJECT

PRJ = "/home/claude/" + PROJECT
PCB = os.path.join(PRJ, PROJECT + ".kicad_pcb")
OUT = os.path.join(PRJ, "jlcpcb")
os.makedirs(OUT, exist_ok=True)
for f in os.listdir(OUT):                       # keep the hand-written README_JLCPCB.md
    if not f.endswith(".md"):
        os.remove(os.path.join(OUT, f))
TMP = "/tmp/jlc_gerbers"
shutil.rmtree(TMP, ignore_errors=True)
os.makedirs(TMP)


def run(*a):
    r = subprocess.run(a, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(r.stdout + r.stderr)
    return r.stdout


# ------------------------------------------------------------------ gerbers + drill
run("kicad-cli", "pcb", "export", "gerbers", "-l",
    "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts",
    "--subtract-soldermask", "--no-x2", "--no-netlist", "--use-drill-file-origin", "-o", TMP + "/", PCB)
run("kicad-cli", "pcb", "export", "drill", "--format", "excellon", "--drill-origin", "plot",
    "--excellon-units", "mm", "--excellon-zeros-format", "decimal", "--excellon-oval-format", "alternate",
    "--excellon-separate-th", "-o", TMP + "/", PCB)
for f in os.listdir(TMP):
    if f.endswith(".gbrjob"):
        os.remove(os.path.join(TMP, f))
zpath = os.path.join(OUT, PROJECT + "_gerbers_jlcpcb.zip")
with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
    for f in sorted(os.listdir(TMP)):
        z.write(os.path.join(TMP, f), f)
GERBER_FILES = sorted(os.listdir(TMP))

# ------------------------------------------------------------------ parts: LCSC numbers
# rev 3.2: from lcsc_parts.py (every LCSC line in stock when checked; the XU316, the sealed USB-C
# sockets and the keys are bought separately)
from lcsc_parts import by_ref, NOT_PLACED
G = {}
for ref, (kind, ln) in by_ref().items():
    if kind == "lcsc":
        refs, val, num, man, mpn, desc, qty, unit, basis, stock, day = ln
        note = "LCSC stock %s on %s" % ("{:,}".format(stock), day) if stock < 1000 else ""
        G[ref] = (num, "%s %s" % (man, mpn), note)
    else:
        refs, val, man, mpn, desc, qty, dk, price, stock, why = ln
        G[ref] = ("", "%s %s" % (man, mpn), "Not at LCSC (%s): bought separately, e.g. DigiKey %s; hand-solder or consign" % (why, dk))
missing = [p["ref"] for p in PARTS if p["ref"] not in G and p["ref"] not in NOT_PLACED]
assert not missing, missing

def refkey(r):
    m = re.match(r"([A-Z]+)(\d+)", r)
    return (m.group(1), int(m.group(2)))

# ------------------------------------------------------------------ BOM (JLC format)
groups = OrderedDict()
for p in PARTS:
    if p["ref"] in NOT_PLACED:
        continue
    lcsc, mpn, note = G[p["ref"]]
    key = (p["value"], p["fp"].split(":")[1], lcsc, mpn)
    groups.setdefault(key, {"refs": [], "note": note})["refs"].append(p["ref"])
rows = []
for (val, fp, lcsc, mpn), g in groups.items():
    refs = sorted(g["refs"], key=refkey)
    rows.append([val, ",".join(refs), fp, lcsc, mpn, len(refs), g["note"]])
rows.sort(key=lambda r: refkey(r[1].split(",")[0]))
bom = os.path.join(OUT, PROJECT + "_BOM_jlcpcb.csv")
with open(bom, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #", "Manufacturer Part", "Quantity", "Notes"])
    w.writerows(rows)

# ------------------------------------------------------------------ CPL (JLC format)
ROT_RULES = [                                   # footprint name regex -> rotation added for JLC
    (r"^USB_C_Receptacle_HRO_TYPE-C-31-M-12", 180),
    (r"^SOT-23", -90),
    (r"QFN-(40|60)", 270),
    (r"WQFN-32", 270),                          # rev 2.4 U14, same convention as the other QFNs
    (r"^TSSOP-", 270),                          # rev 2.4 U15
    (r"^SOIC-", 270),
    (r"^MSOP-", 270),
]
pos = "/tmp/jlc_pos.csv"
run("kicad-cli", "pcb", "export", "pos", "--side", "front", "--format", "csv", "--units", "mm",
    "--use-drill-file-origin", "-o", pos, PCB)
cpl_rows = []
corrected = {}
with open(pos) as f:
    for r in csv.DictReader(f):
        ref = r["Ref"]
        if ref in NOT_PLACED:
            continue
        rot = float(r["Rot"])
        for pat, add in ROT_RULES:
            if re.search(pat, r["Package"]):
                rot += add
                corrected[ref] = (r["Package"], add)
                break
        rot %= 360
        cpl_rows.append([ref, "%.4f" % float(r["PosX"]), "%.4f" % float(r["PosY"]),
                         "Top" if r["Side"] == "top" else "Bottom", "%g" % rot])
cpl_rows.sort(key=lambda r: refkey(r[0]))
cpl = os.path.join(OUT, PROJECT + "_CPL_jlcpcb.csv")
with open(cpl, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
    w.writerows(cpl_rows)

bom_refs = sorted(sum((r[1].split(",") for r in rows), []), key=refkey)
cpl_refs = [r[0] for r in cpl_rows]
assert bom_refs == sorted(cpl_refs, key=refkey), (set(bom_refs) ^ set(cpl_refs))
print("gerber files:", len(GERBER_FILES), GERBER_FILES)
print("BOM lines:", len(rows), "parts:", len(bom_refs), "| without LCSC #:",
      [r[1] for r in rows if not r[3]])
print("CPL parts:", len(cpl_rows), "| rotation-corrected:", len(corrected))
