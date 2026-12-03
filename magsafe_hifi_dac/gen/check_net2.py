"""Compare KiCad-exported netlist with the intended design netlist."""
import sys
import sexp
from sexp import find, find1
from design2 import netmap, PARTS

net = sexp.parse(open(sys.argv[1]).read())
nets = find1(net, "nets")
got = {}
for n in find(nets, "net"):
    name = find1(n, "name")[1]
    nodes = frozenset((find1(nd, "ref")[1], find1(nd, "pin")[1]) for nd in find(n, "node"))
    got[name] = nodes

want = {k: frozenset(v) for k, v in netmap().items()}
ok = True
gotsets = {v: k for k, v in got.items()}
for name, nodes in sorted(want.items()):
    if nodes in gotsets:
        continue
    ok = False
    # find best overlap
    best = max(got.items(), key=lambda kv: len(kv[1] & nodes))
    print("MISMATCH %-10s want-got=%s  got-want=%s  (closest %s)" % (
        name, sorted(nodes - best[1]), sorted(best[1] - nodes), best[0]))
# extra connected nets not in design
wantsets = set(want.values())
for name, nodes in got.items():
    if nodes not in wantsets and len(nodes) > 1:
        ok = False
        print("EXTRA net", name, sorted(nodes))
# pins that should be NC
for p in PARTS:
    for pin, n in p["nets"].items():
        if n is None:
            for name, nodes in got.items():
                if (p["ref"], pin) in nodes and len(nodes) > 1:
                    ok = False
                    print("NC pin connected:", p["ref"], pin, name)
# components present
comps = {find1(c, "ref")[1] for c in find(find1(net, "components"), "comp")}
missing = {p["ref"] for p in PARTS} - comps
if missing:
    ok = False
    print("missing comps", missing)
print("NETLIST OK" if ok else "NETLIST HAS ERRORS", "| nets:", len(want), "| comps:", len(comps))
print({k: sorted(v) for k, v in got.items() if k.startswith("/")}.keys())
