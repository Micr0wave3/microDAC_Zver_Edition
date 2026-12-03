"""Rev 2.3, step 3: the XMOS east-side GPIOs (pins 40/41/43) and the north-west group (53-58) are
walled in by existing routes; the free pins in the pocket north of the chip (46, 47, 48, 50, 51)
can get out once the 1.8 V trunk segment that closes the pocket is moved. This reassigns the
button nets to those pins and removes that segment (it is re-routed afterwards)."""
import pcbnew
from pcblib import OX, OY
from design2 import BY_REF
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
L = pcbnew.ToMM
CUT = [((31.82, 68.17), (35.84, 68.17)), ((36.51, 67.5), (35.84, 68.17))]
def pt(v): return (round(L(v.x) - OX, 2), round(L(v.y) - OY, 2))
seen, gone = set(), []
for t in list(b.GetTracks()):
    if t.GetNetname() != "/+1V8_D" or t.GetClass() == "PCB_VIA":
        continue
    a, c = pt(t.GetStart()), pt(t.GetEnd())
    if ((a, c) in CUT or (c, a) in CUT) and t.m_Uuid.AsString() not in seen:
        seen.add(t.m_Uuid.AsString()); gone.append(t)
assert len(gone) == 2, len(gone)
for t in gone:
    b.Delete(t)
u9 = b.FindFootprintByReference("U9")
NAMES = {"40": "X0D29", "41": "X0D35", "43": "X0D36", "54": "X0D30", "46": "X0D40", "48": "X0D42", "50": "X0D41", "51": "X0D43", "47": "X0D39"}
def net(name):
    n = b.FindNet(name)
    if n is None:
        n = pcbnew.NETINFO_ITEM(b, name); b.Add(n)
    return n
nets = BY_REF["U9"]["nets"]
for pad in u9.Pads():
    num = pad.GetNumber()
    if num in NAMES:
        want = nets.get(num)
        pad.SetNet(net("/" + want) if want else net("unconnected-(U9-%s-Pad%s)" % (NAMES[num], num)))
pcbnew.SaveBoard(PCB, b)
print({p.GetNumber(): p.GetNetname() for p in u9.Pads() if p.GetNumber() in NAMES})
