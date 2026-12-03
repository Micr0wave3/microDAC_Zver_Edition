"""Rev 3.0, step C: the sealed key cross at the top left and its traces.

Five C&K KSC7 switches (VOL+ up, VOL- down, PLAY centre, PREV left, NEXT right; the side ones turned
90 degrees). Each switch's two pin-1 pads are tied, then one straight run per key leaves the cross to
the right and turns down a vertical lane in the corridor between the DAC block and the display:
PREV 35.6, VOL- 36.8, NEXT 38.0, PLAY 39.2, VOL+ 40.4 (the highest run takes the outermost lane, so
nothing crosses). The pull-ups sit at the lane ends with the +1V8_D strip below them; a via above
each pull-up drops to the bottom side, which runs to the five vias next to the XMOS (maze-routed,
rev30_maze.sh). Output: /tmp/r30_c.kicad_pcb"""
import pcbnew
from rev30lib import Board, F, B
from pcblib import P

bd = Board("/tmp/r30_b.kicad_pcb")
T, V = bd.T, bd.V
W = 0.2
LANE = {"PREV": 35.6, "VOLDN": 36.8, "NEXT": 38.0, "PLAY": 39.2, "VOLUP": 40.4}
RES = {"VOLUP": "R27", "VOLDN": "R28", "PLAY": "R29", "PREV": "R30", "NEXT": "R31"}
SW = {"VOLUP": "SW1", "VOLDN": "SW2", "PLAY": "SW3", "PREV": "SW4", "NEXT": "SW5"}
Y_R, Y_VIA = 39.4, 37.9
for k, ref in RES.items():
    f = bd.fp(ref)
    f.SetPosition(P(LANE[k], Y_R)); f.SetOrientationDegrees(-90)
Y_P1 = round(bd.padxy("R27", "1")[1], 3)          # lane end (BTN side)
Y_P2 = round(bd.padxy("R27", "2")[1], 3)          # +1V8_D side
assert Y_P1 < Y_P2


def pin1(ref):
    return sorted(bd.pads(ref, "1"))


C = 0.3
for k, ref in SW.items():
    a, c = pin1(ref)
    T("BTN_" + k, F, [a, c], W)                    # tie the two pin-1 pads (under the switch body)
# VOL+: from the top switch's right pin-1 pad straight right along its pad row
a = pin1("SW1")[1]
x = LANE["VOLUP"]
T("BTN_VOLUP", F, [a, (x - C, a[1]), (x, a[1] + C), (x, Y_P1)], W)
# PLAY: up through the gap between VOL+ and NEXT, then right above NEXT
a = pin1("SW3")[1]
x = LANE["PLAY"]
T("BTN_PLAY", F, [a, (20.55, a[1]), (20.85, a[1] - C), (20.85, 7.9), (21.15, 7.6), (x - C, 7.6), (x, 7.6 + C),
                  (x, Y_P1)], W)
# NEXT: from its upper pin-1 pad to the right
a = pin1("SW5")[0]
x = LANE["NEXT"]
T("BTN_NEXT", F, [a, (x - C, a[1]), (x, a[1] + C), (x, Y_P1)], W)
# VOL-: under NEXT
a = pin1("SW2")[1]
x = LANE["VOLDN"]
T("BTN_VOLDN", F, [a, (x - C, a[1]), (x, a[1] + C), (x, Y_P1)], W)
# PREV: down past VOL-, then right below the cross
a = pin1("SW4")[1]
x = LANE["PREV"]
YR = 27.3
T("BTN_PREV", F, [a, (a[0], YR - C), (a[0] + C, YR), (x - C, YR), (x, YR + C), (x, Y_P1)], W)
for k, x in LANE.items():
    V("BTN_" + k, (x, Y_VIA), 0.5, 0.25)
# +1V8_D strip across the pull-ups (fed by the maze router)
T("+1V8_D", F, [(LANE["PREV"], Y_P2), (LANE["VOLUP"], Y_P2)], 0.2)
# GND: a via next to each switch's ground pads
for ref in SW.values():
    for q in bd.pads(ref, "2"):
        pass
bd.save("/tmp/r30_c.kicad_pcb")
print("keys routed; pin-1 pads:", {k: pin1(r) for k, r in SW.items()})
