"""Rev 3.2: the DAC's two 15 uF FILT capacitors (0805, none in stock at LCSC) become 10 uF + 4.7 uF
0603 pairs in parallel.

- FILT- : C46 (10 uF) moves 0.45 mm right, C93 (4.7 uF) sits on its left; both keep the old pads'
  orientation (FILT_N below, NEG_VA above), so the existing tracks still end inside C46's pads.
- FILT+ : C45 (10 uF) stays where it was, C92 (4.7 uF) goes on its right, 0.33 mm higher (clear of
  R24). The +1V8_DAC and +1V8_A copper C92 lands on is ripped; the maze router lays it again.
python3 rev32_filt.py SRC DST"""
import sys, shutil
import pcbnew
from rev30lib import Board, F
from rev31lib import PRO

SRC, DST = sys.argv[1], sys.argv[2]
shutil.copy(PRO, SRC.replace(".kicad_pcb", ".kicad_pro"))
bd = Board(SRC)
b = bd.b

RIP = {   # (net, end, end) segments C92 / the new C45 pads land on, and the FILT_P stub of the old pad
    ("/+1V8_A", (25.5475, 34.96), (25.8, 34.96)), ("/+1V8_A", (25.8, 34.96), (27.1083, 36.2683)),
    ("/+1V8_A", (27.1083, 36.2683), (27.9936, 36.2683)),
    ("/+1V8_DAC", (27.2078, 34.9209), (25.7791, 33.4922)), ("/+1V8_DAC", (27.2078, 35.1875), (27.2078, 34.9209)),
    ("/+1V8_DAC", (28.5985, 35.1822), (27.213, 35.1822)), ("/+1V8_DAC", (28.15, 35.75), (27.2134, 35.1822)),
    ("/+1V8_DAC", (26.45, 37.65), (27.6, 36.8)),
    ("/FILT_P", (25.8, 36.86), (25.2259, 36.86)), ("/FILT_P", (24.45, 37.95), (25.25, 37.15)),
}
want = {(n, tuple(sorted([a, c]))) for n, a, c in RIP}
for t in list(b.GetTracks()):
    if t.GetClass() == "PCB_VIA":
        if t.GetNetname() == "/+1V8_DAC" and bd.pt(t.GetPosition()) == (27.6, 36.8):
            b.Delete(t)
        continue
    k = (t.GetNetname(), tuple(sorted([bd.pt(t.GetStart()), bd.pt(t.GetEnd())])))
    if k in want:
        b.Delete(t); want.discard(k)
assert not want, want

bd.swap_fp("C46", 18.65, 35.91, 90)
bd.new_fp("C93", 17.19, 35.91, 90)
bd.swap_fp("C45", 25.8, 35.91, 90)
bd.new_fp("C92", 27.27, 35.58, 90)
for ref in ("C45", "C92", "C46", "C93"):
    print(ref, [(p.GetNumber(), p.GetNetname(), bd.padxy(ref, p.GetNumber())) for p in bd.fp(ref).Pads()])
T = bd.T
T("FILT_N", F, [bd.padxy("C93", "1"), bd.padxy("C46", "1")], w=0.2)
T("NEG_VA", F, [bd.padxy("C93", "2"), bd.padxy("C46", "2")], w=0.2)
T("FILT_P", F, [bd.padxy("C45", "1"), bd.padxy("C92", "1")], w=0.2)
T("+1V8_A", F, [bd.padxy("C45", "2"), bd.padxy("C92", "2")], w=0.2)
T("FILT_P", F, [(24.45, 37.95), (25.45, 36.95)], w=0.2)        # from U13 pin 5 into C45's pad
print("courtyard overlaps:", bd.overlaps(["C45", "C46", "C92", "C93"]))
bd.save(DST)
shutil.copy(PRO, DST.replace(".kicad_pcb", ".kicad_pro"))
