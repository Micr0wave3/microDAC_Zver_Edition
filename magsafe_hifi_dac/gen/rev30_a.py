"""Rev 3.0, step A: from the rev 2.5 board, take out the copper of everything that moves and swap the
sealed parts in.

- display (D8-D87, U16 and its parts) and key copper out; the five key vias next to the XMOS and their
  top traces stay, re-labelled for the new lane order (design2: U9 pins 46-51)
- J1 / J4 -> Amphenol 124019772112A (IPX8), J2 -> PJ31060-I (4-pole), SW1-SW5 -> C&K KSC7 (IP67)
- the old USB-C shell keep-outs go (the new receptacles are sealed plastic bodies)
Output: /tmp/r30_a.kicad_pcb"""
import sys
import pcbnew
from rev30lib import Board, F, B, IN2, L
from design2 import BY_REF

SRC = "/tmp/claude-0/-home-claude/99f60812-9ac3-5898-a8ad-0e3537ec33f4/scratchpad/board25_final.kicad_pcb"
OUTP = "/tmp/r30_a.kicad_pcb"
bd = Board(SRC)
b = bd.b

# ---------------------------------------------------------------- display copper
n = bd.delete_net_copper(["SPEC_SW%d" % i for i in range(1, 13)] + ["SPEC_CS%d" % i for i in range(1, 17)]
                         + ["LED_5V", "SPEC_RSET", "SPEC_SDB"])
for z in list(b.Zones()):
    if z.GetZoneName() in ("LED_5V_IN2", "USB_C_SHELL", "USB_C_SHELL_J4"):
        b.Delete(z)
print("display copper removed:", n)

# ---------------------------------------------------------------- key copper
# keep the vias near the XMOS and the top traces from them into U9; re-label for the new lane order
RELABEL = {37.8: "BTN_PREV", 38.5: "BTN_VOLDN", 39.2: "BTN_NEXT", 39.9: "BTN_PLAY", 40.6: "BTN_VOLUP"}
keep_by_old = {}
for t in b.GetTracks():
    if t.GetNetname().startswith("/BTN_") and t.GetClass() == "PCB_VIA":
        x, y = bd.pt(t.GetPosition())
        if y > 60:
            keep_by_old[t.GetNetname()] = RELABEL[round(x, 1)]
gone = 0
for t in list(b.GetTracks()):
    nm = t.GetNetname()
    if not nm.startswith("/BTN_"):
        continue
    if t.GetClass() == "PCB_VIA":
        keep = bd.pt(t.GetPosition())[1] > 60
    else:
        keep = t.GetLayer() == F and min(bd.pt(t.GetStart())[1], bd.pt(t.GetEnd())[1]) > 62.0
    if keep:
        t.SetNet(bd.net(keep_by_old[nm]))
    else:
        b.Delete(t); gone += 1
for p in bd.fp("U9").Pads():
    want = BY_REF["U9"]["nets"].get(p.GetNumber())
    if want and (want.startswith("BTN_") or want == "ADC_DOUT"):
        p.SetNet(bd.net(want))
print("key copper removed:", gone, "| relabelled:", keep_by_old)

# old +1V8_D pull-up strip and its feed (the feed starts mid-strip, so the rip-up walker can't see it)
def same(p, q):
    return abs(p[0] - q[0]) < 0.02 and abs(p[1] - q[1]) < 0.02
strip = [((44.0, 40.51), (49.6, 40.51)), ((47.5, 40.51), (47.5, 56.46)), ((47.5, 56.46), (46.6, 57.36))]
for t in list(b.GetTracks()):
    if t.GetNetname() == "/+1V8_D" and t.GetClass() == "PCB_TRACK":
        s, e = bd.pt(t.GetStart()), bd.pt(t.GetEnd())
        if any((same(s, a) and same(e, c)) or (same(s, c) and same(e, a)) for a, c in strip):
            b.Delete(t)

# ---------------------------------------------------------------- copper of parts that move
MOVE = (["U16", "R42", "R43", "R44", "C76", "C77", "C78", "C79", "J1", "J4", "J2", "R41", "D5", "D6"]
        + ["SW%d" % i for i in range(1, 6)] + ["R%d" % i for i in range(27, 32)])
bd.rip_from_pads(MOVE, verbose=True)

# ---------------------------------------------------------------- sealed parts in
CROSS = {"SW3": (15.7, 14.5, 0), "SW1": (15.7, 6.5, 0), "SW2": (15.7, 22.5, 0),
         "SW4": (7.2, 14.5, 270), "SW5": (24.2, 14.5, 270)}
for ref, (x, y, r) in CROSS.items():
    bd.swap_fp(ref, x, y, r)
EDGE = 95.0
bd.swap_fp("J1", 32.0, EDGE - 1.575, 0)
bd.swap_fp("J4", 18.0, EDGE - 1.575, 0)
bd.swap_fp("J2", 6.0, 57.0 - 7.15, 180)       # body front face on the notch edge, nose into the wall
bd.save(OUTP)
print("saved", OUTP)
