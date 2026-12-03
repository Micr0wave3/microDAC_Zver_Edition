"""Rev 2.3, step 1: make J3 match the XMOS XTAG 4 pinout (rows were swapped).

XTAG4 xSYS2: 1 VREF_JTAG, 2 TMS, 3 GND, 4 TCK, 5 GND, 6 TDO, 7 GND, 8 TDI, 9 GND, 10 RST_N,
11 VREF_LINK, 12 XL_DN1, 13 GND, 14 XL_DN0, 15 GND, 16 XL_UP0, 17 GND, 18 XL_UP1, 19 GND, 20 GPO.
Rev 2.2 had every odd/even pair the other way round. This removes the copper that ran to the old
pads (whole routes of the two-pad nets, only the J3 branch of RST_N and +1V8_D, and the GND
fan-outs on the even row), then swaps the pad nets pairwise. j3_fix_route.py re-routes."""
import math
from collections import defaultdict
import pcbnew

PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
j3 = b.FindFootprintByReference("J3")
pads = {p.GetNumber(): p for p in j3.Pads()}
TOL = 1000  # nm


def uid(t):
    return t.m_Uuid.AsString()


def key(p):
    return (round(p.x / TOL), round(p.y / TOL))


def inside(pad, pt):
    return pad.HitTest(pt)


def branch(net, start_pad, through_vias=True):
    """Tracks/vias reachable from start_pad along the net, stopping at other pads or junctions."""
    items = [t for t in b.GetTracks() if t.GetNetname() == net]
    others = [p for fp in b.GetFootprints() for p in fp.Pads()
              if p.GetNetname() == net and not (fp.GetReference() == "J3" and p.GetNumber() == start_pad.GetNumber())]
    ends = defaultdict(list)
    for t in items:
        if t.GetClass() == "PCB_VIA":
            ends[key(t.GetPosition())].append(t)
        else:
            ends[key(t.GetStart())].append(t); ends[key(t.GetEnd())].append(t)
    seen, todo = set(), []
    for t in items:
        if t.GetClass() != "PCB_VIA" and (inside(start_pad, t.GetStart()) or inside(start_pad, t.GetEnd())):
            todo.append(t)
    while todo:
        t = todo.pop()
        if uid(t) in seen:
            continue
        seen.add(uid(t))
        yield t
        pts = [t.GetPosition()] if t.GetClass() == "PCB_VIA" else [t.GetStart(), t.GetEnd()]
        for pt in pts:
            if inside(start_pad, pt) or any(o.HitTest(pt) for o in others):
                continue
            nxt = [u for u in ends[key(pt)] if uid(u) not in seen]
            n_tracks = sum(1 for u in ends[key(pt)] if u.GetClass() != "PCB_VIA")
            if n_tracks >= 3:                      # junction: the rest of the net carries on
                continue
            for u in nxt:
                if u.GetClass() == "PCB_VIA" and not through_vias:
                    seen.add(uid(u)); yield u      # fan-out via: remove it, but don't go further
                    continue
                todo.append(u)


WHOLE = ["/TMS", "/TCK", "/TDO", "/TDI", "/XL_DN0", "/XL_DN1", "/XL_UP0", "/XL_UP1"]
kill = {}
for t in b.GetTracks():
    if t.GetNetname() in WHOLE:
        kill[uid(t)] = t
for num in ("9",):
    for t in branch("/RST_N", pads[num]):
        kill[uid(t)] = t
for num in ("2", "12"):
    for t in branch("/+1V8_D", pads[num]):
        kill[uid(t)] = t
for num in ("4", "6", "8", "10", "14", "16", "18", "20"):
    for t in branch("GND", pads[num], through_vias=False):
        kill[uid(t)] = t
summary = defaultdict(int)
for t in kill.values():
    summary[(t.GetNetname(), t.GetClass())] += 1
for t in list(kill.values()):
    b.Delete(t)

# swap the nets of each odd/even pair
old = {n: p.GetNet() for n, p in pads.items()}
for k in range(1, 21, 2):
    a, c = str(k), str(k + 1)
    pads[a].SetNet(old[c]); pads[c].SetNet(old[a])
# pin 20 (XTAG GPO) stays unconnected: give it KiCad's own unconnected-pin net name
n20 = "unconnected-(J3-Pin_20-Pad20)"
ni = b.FindNet(n20)
if ni is None:
    ni = pcbnew.NETINFO_ITEM(b, n20); b.Add(ni)
pads["20"].SetNet(ni)
if pads["19"].GetNetname().startswith("unconnected-"):
    pads["19"].SetNet(b.FindNet("GND"))
pcbnew.SaveBoard(PCB, b)
print("removed:", dict(summary))
print("J3 now:", {n: pads[n].GetNetname() for n in sorted(pads, key=int)})
