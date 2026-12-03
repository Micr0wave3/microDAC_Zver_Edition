"""EasyEDA Pro import packages, laid out like KiCad's 'Archive Project' zip.

magsafe_hifi_dac_easyeda_import.zip : project files at the zip root + every symbol and footprint
                                      library the design uses (standard ones copied locally)
magsafe_hifi_dac_easyeda_pcb_only.zip: board + footprints only
Copper pours stay filled, so the board is complete if the zip is opened in KiCad instead;
EasyEDA rebuilds them on import anyway."""
import os, shutil, subprocess, sys
import pcbnew
import sexp
from sexp import find, find1, dump, Sym

N = "magsafe_hifi_dac"
PRJ = "/home/claude/" + N
OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/easyeda_pkg"
shutil.rmtree(OUT, ignore_errors=True)
os.makedirs(OUT)

for f in [N + ".kicad_pro", N + ".kicad_prl", N + ".kicad_sch", N + ".kicad_sym"]:
    shutil.copy(os.path.join(PRJ, f), OUT)

# the board, plus a local copy of every footprint it uses
b = pcbnew.LoadBoard(os.path.join(PRJ, N + ".kicad_pcb"))
libs = {}
for fp in b.GetFootprints():
    lid = fp.GetFPID()
    libs.setdefault(str(lid.GetLibNickname()), set()).add(str(lid.GetLibItemName()))
shutil.copy(os.path.join(PRJ, N + ".kicad_pcb"), OUT)       # as saved: stack-up and fills intact
rows = []
for lib, names in sorted(libs.items()):
    os.makedirs(os.path.join(OUT, lib + ".pretty"), exist_ok=True)
    src = os.path.join(PRJ, lib + ".pretty") if lib == N else "/usr/share/kicad/footprints/%s.pretty" % lib
    for n in sorted(names):
        shutil.copy(os.path.join(src, n + ".kicad_mod"), os.path.join(OUT, lib + ".pretty"))
    rows.append('  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.pretty")(options "")(descr ""))' % (lib, lib))
open(os.path.join(OUT, "fp-lib-table"), "w").write("(fp_lib_table\n  (version 7)\n" + "\n".join(rows) + "\n)\n")

# one .kicad_sym per standard library, taken from the symbols embedded in the schematic
sch = sexp.parse(open(os.path.join(OUT, N + ".kicad_sch")).read())
sl = {}
for s in find(find1(sch, "lib_symbols"), "symbol"):
    lib, name = str(s[1]).split(":", 1)
    if lib != N:
        s2 = list(s); s2[1] = name
        sl.setdefault(lib, []).append(s2)
srows = ['  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.kicad_sym")(options "")(descr "Project symbols"))' % (N, N)]
for lib, syms in sorted(sl.items()):
    doc = [Sym("kicad_symbol_lib"), [Sym("version"), Sym("20220914")], [Sym("generator"), Sym("kicad_symbol_editor")]] + syms
    open(os.path.join(OUT, lib + ".kicad_sym"), "w").write(dump(doc) + "\n")
    srows.append('  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.kicad_sym")(options "")(descr ""))' % (lib, lib))
open(os.path.join(OUT, "sym-lib-table"), "w").write("(sym_lib_table\n  (version 7)\n" + "\n".join(srows) + "\n)\n")

full = os.path.join(PRJ, N + "_easyeda_import.zip")
pcb_only = os.path.join(PRJ, N + "_easyeda_pcb_only.zip")
for z in (full, pcb_only):
    if os.path.exists(z):
        os.remove(z)
subprocess.run(["zip", "-qr", full, "."], cwd=OUT, check=True)
subprocess.run("zip -qr %s %s.kicad_pro %s.kicad_pcb fp-lib-table *.pretty" % (pcb_only, N, N), cwd=OUT, shell=True, check=True)
print("libraries:", len(libs), "footprint libs,", len(sl) + 1, "symbol libs ->", full, pcb_only)

# KiCad-only project zip: everything KiCad needs to open, check and 3D-export the board
kz = os.path.join(PRJ, N + "_kicad.zip")
if os.path.exists(kz):
    os.remove(kz)
items = [N + e for e in (".kicad_pro", ".kicad_prl", ".kicad_sch", ".kicad_pcb", ".kicad_sym", ".pretty", ".3dshapes")]
items += [d for d in ("art",) if os.path.isdir(os.path.join(PRJ, d))]
subprocess.run(["zip", "-qr", kz] + items + ["fp-lib-table", "sym-lib-table"], cwd=PRJ, check=True)
print("KiCad project zip ->", kz)
