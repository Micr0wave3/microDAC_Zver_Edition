"""Board <-> design parity: every footprint present, every pad on the net the design says,
footprint paths matching the schematic symbols (so KiCad's 'Update PCB from schematic' is a no-op)."""
import sys, uuid
import pcbnew
import sexp
from sexp import find, find1
from design2 import PARTS, PROJECT

PCB = "/home/claude/%s/%s.kicad_pcb" % (PROJECT, PROJECT)
SCH = "/home/claude/%s/%s.kicad_sch" % (PROJECT, PROJECT)
GLOBAL = {"GND"}
def kname(n):
    return n if n in GLOBAL else "/" + n

b = pcbnew.LoadBoard(PCB)
fps = {fp.GetReference(): fp for fp in b.GetFootprints()}
errors = 0
for p in PARTS:
    fp = fps.get(p["ref"])
    if fp is None:
        print("MISSING footprint", p["ref"]); errors += 1; continue
    if fp.GetValue() != p["value"]:
        print("VALUE", p["ref"], fp.GetValue(), "!=", p["value"]); errors += 1
    if str(fp.GetFPID().GetUniStringLibId()) != p["fp"]:
        print("FOOTPRINT", p["ref"], fp.GetFPID().GetUniStringLibId(), "!=", p["fp"]); errors += 1
    for pd in fp.Pads():
        num = pd.GetNumber()
        if not num:
            continue
        want = p["nets"].get(num)
        got = pd.GetNetname()
        if got.startswith("unconnected-("):     # KiCad's own name for an unused pin
            got = ""
        if (want is None and got) or (want is not None and got != kname(want)):
            print("PAD", p["ref"], num, "board:", got or "-", "design:", want or "-"); errors += 1
extra = set(fps) - {p["ref"] for p in PARTS}
if extra:
    print("EXTRA footprints", sorted(extra)); errors += 1

# symbol UUIDs in the schematic vs footprint paths on the board
S = sexp.parse(open(SCH).read())
sym_uuid = {}
for s in find(S, "symbol"):
    ref = None
    for prop in find(s, "property"):
        if prop[1] == "Reference":
            ref = prop[2]
    u = find1(s, "uuid")
    if ref and u and not str(ref).startswith("#"):
        sym_uuid[str(ref)] = str(u[1])
for ref, fp in fps.items():
    path = fp.GetPath().AsString()
    if ref in sym_uuid and path.strip("/") != sym_uuid[ref]:
        print("PATH", ref, path, "!= symbol", sym_uuid[ref]); errors += 1
print("PCB PARITY", "OK" if not errors else "FAILED (%d)" % errors, "| footprints:", len(fps), "| symbols:", len(sym_uuid))
