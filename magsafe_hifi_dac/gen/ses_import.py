"""Import a Specctra SES file into a pcbnew board (all four copper layers)."""
import re
import pcbnew
import sexp
from sexp import find, find1
from pcblib import mm

LAYERS = {"F.Cu": pcbnew.F_Cu, "In1.Cu": pcbnew.In1_Cu, "In2.Cu": pcbnew.In2_Cu, "B.Cu": pcbnew.B_Cu}


def import_ses(board, ses_path, skip=("GND",)):
    S = sexp.parse(open(ses_path).read())
    routes = find1(S, "routes")
    res = find1(routes, "resolution")
    scale = {"um": 1e-3, "mm": 1.0, "mil": 0.0254, "inch": 25.4}[str(res[1])] / float(res[2])
    existing = set()
    for t in board.GetTracks():
        if t.GetClass() == "PCB_TRACK":
            a, b = t.GetStart(), t.GetEnd()
            existing.add((t.GetNetname(), a.x, a.y, b.x, b.y)); existing.add((t.GetNetname(), b.x, b.y, a.x, a.y))
        else:
            existing.add((t.GetNetname(), t.GetPosition().x, t.GetPosition().y))

    def P(x, y):
        return pcbnew.VECTOR2I(mm(float(x) * scale), mm(-float(y) * scale))

    nt = nv = 0
    for n in find(find1(routes, "network_out"), "net"):
        name = str(n[1])
        if name in skip:
            continue
        net = board.FindNet(name)
        for w in find(n, "wire"):
            path = find1(w, "path")
            layer, width = str(path[1]), float(path[2]) * scale
            c = path[3:]
            pts = [P(c[i], c[i + 1]) for i in range(0, len(c) - 1, 2)]
            for a, b in zip(pts, pts[1:]):
                if (name, a.x, a.y, b.x, b.y) in existing or (a.x == b.x and a.y == b.y):
                    continue
                t = pcbnew.PCB_TRACK(board)
                t.SetStart(a); t.SetEnd(b); t.SetLayer(LAYERS[layer]); t.SetWidth(mm(round(width, 3))); t.SetNet(net)
                board.Add(t); nt += 1
        for v in find(n, "via"):
            p = P(v[2], v[3])
            if (name, p.x, p.y) in existing:
                continue
            vv = pcbnew.PCB_VIA(board)
            vv.SetPosition(p); vv.SetViaType(pcbnew.VIATYPE_THROUGH); vv.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
            m_ = re.search(r"(\d+):(\d+)_um", str(v[1]))
            d, dr = (int(m_.group(1)) / 1000, int(m_.group(2)) / 1000) if m_ else (0.5, 0.25)
            vv.SetWidth(mm(d)); vv.SetDrill(mm(dr)); vv.SetNet(net)
            board.Add(vv); nv += 1
    return nt, nv


def unconnected(board_path):
    import subprocess, json
    subprocess.run(["kicad-cli", "pcb", "drc", "--format", "json", "--schematic-parity", "-o", "/tmp/drc.json",
                    board_path], capture_output=True)
    try:
        d = json.load(open("/tmp/drc.json"))
    except Exception:
        subprocess.run(["kicad-cli", "pcb", "drc", "--format", "json", "-o", "/tmp/drc.json", board_path],
                       capture_output=True)
        d = json.load(open("/tmp/drc.json"))
    return d
