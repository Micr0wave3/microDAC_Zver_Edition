"""Bring the routed board in line with the schematic the way KiCad 8+ checks it, and attach
the bundled 3D models. Safe to run more than once.

- Description field on every footprint, copied from its schematic symbol
- KiCad's 'unconnected-(REF-PIN-PadN)' nets on unused pins, as in the schematic netlist
- U10 footprint from the project library (KiCad 8+ renamed the library's 208-mil SOIC-8)
- every 3D model from <project>.3dshapes, referenced through ${KIPRJMOD}: KiCad 9/10 don't
  resolve the KICAD6/7_3DMODEL_DIR paths the standard footprints carry, and the library has no
  model at all for J1/J4, J2, the keys, U9, U10 and U17
Zones are refilled afterwards; geometry is not touched."""
import os, subprocess, sys
import pcbnew
import sexp
from sexp import find, find1
from design2 import PARTS, PROJECT, BY_REF

PRJ = "/home/claude/" + PROJECT
PCB = os.path.join(PRJ, PROJECT + ".kicad_pcb")
NET = "/tmp/sync_net.net"
subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadsexpr", "-o", NET,
                os.path.join(PRJ, PROJECT + ".kicad_sch")], check=True, capture_output=True)

pin_net = {}
for n in find(find1(sexp.parse(open(NET).read()), "nets"), "net"):
    name = str(find1(n, "name")[1])
    for node in find(n, "node"):
        pin_net[(str(find1(node, "ref")[1]), str(find1(node, "pin")[1]))] = name

M3D = "${KIPRJMOD}/%s.3dshapes/" % PROJECT
MODELS = {"J1": "USB_C_Receptacle_Amphenol_124019772112A.step",       # rev 3.0: sealed USB-C (models_rev30.py)
          "J4": "USB_C_Receptacle_Amphenol_124019772112A.step",
          "J2": "Jack_3.5mm_PJ31060-I_Horizontal.step",                 # rev 3.0: 4-pole jack
          "U9": "XMOS_QFN-60_7x7mm_P0.4mm.step",
          "U10": "SOIC-8_5.23x5.23mm_P1.27mm.step"}
SHAPES = os.path.join(PRJ, PROJECT + ".3dshapes")
for f in MODELS.values():
    assert os.path.exists(os.path.join(SHAPES, f)), f
BUNDLED = set(os.listdir(SHAPES))

b = pcbnew.LoadBoard(PCB)
desc = {p["ref"]: p["desc"] for p in PARTS}
n_desc = n_net = n_val = 0
mismatch = []
missing = set()
for fp in b.GetFootprints():
    ref = fp.GetReference()
    if desc.get(ref) and (not fp.HasProperty("Description") or fp.GetProperty("Description") != desc[ref]):
        fp.SetProperty("Description", desc[ref]); n_desc += 1
    part = BY_REF.get(ref)                    # rev 3.2: value and MPN follow design2 too
    if part:
        if fp.GetValue() != part["value"]:
            fp.SetValue(part["value"]); n_val += 1
        if part.get("mpn") and (not fp.HasProperty("MPN") or fp.GetProperty("MPN") != part["mpn"]):
            fp.SetProperty("MPN", part["mpn"]); n_val += 1
    for pad in fp.Pads():
        want = pin_net.get((ref, pad.GetNumber()))
        if not want:
            continue
        have = pad.GetNetname()
        if have == "":
            if want.startswith("unconnected-("):
                ni = b.FindNet(want)
                if ni is None:
                    ni = pcbnew.NETINFO_ITEM(b, want); b.Add(ni)
                pad.SetNet(ni); n_net += 1
            else:
                mismatch.append((ref, pad.GetNumber(), have, want))
        elif have != want:
            mismatch.append((ref, pad.GetNumber(), have, want))
    if ref == "U10":
        fp.SetFPID(pcbnew.LIB_ID(PROJECT, "SOIC-8_5.23x5.23mm_P1.27mm"))
    if ref in MODELS:
        ms = fp.Models()
        if len(ms):
            ms[0].m_Filename = M3D + MODELS[ref]
            while len(fp.Models()) > 1:
                fp.Models().pop()
        else:
            m = pcbnew.FP_3DMODEL(); m.m_Filename = M3D + MODELS[ref]; fp.Add3DModel(m)
    ms = fp.Models()                          # library models -> bundled copies, same placement
    for i in range(len(ms)):                  # (index access: iterating the list yields copies)
        m = ms[i]
        base = os.path.splitext(m.m_Filename.split("/")[-1])[0] + ".step"
        if base in BUNDLED:
            m.m_Filename = M3D + base
        elif not fp.GetReference().startswith("H"):
            missing.add((ref, m.m_Filename))
assert not mismatch, mismatch[:10]
assert not missing, sorted(missing)[:10]

filler = pcbnew.ZONE_FILLER(b)
filler.Fill(b.Zones())
pcbnew.SaveBoard(PCB, b)
print("descriptions set:", n_desc, "| values / MPNs set:", n_val, "| unconnected-pin nets assigned:", n_net,
      "| footprints with a bundled model:", sum(1 for fp in b.GetFootprints()
                                                 if any(m.m_Filename.startswith(M3D) for m in fp.Models())))
