"""Rev 3.0: renders of the case with the board (KiCad 10's renderer). The case parts go onto a copy
of the board as 3D models of an empty footprint at the board origin (their frame is the KiCad
model frame: X = x, Y = -y, Z = 0 on the board's top face).
python3 case_render_rev30.py   -> case/renders/*.png"""
import os, subprocess
import pcbnew
from pcblib import P

K10 = "/opt/k10"
WORK = "/root/e"                    # inside the KiCad 10 chroot
SRC = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
OUT = "/home/claude/magsafe_hifi_dac/case/renders"
PARTS = ["tray", "lid", "keypad", "jack_seal", "lock_strip", "window_display", "window_xmos", "window_led"]


def board_with(models, name):
    """models: list of (part, z offset, opacity)"""
    b = pcbnew.LoadBoard(SRC)
    f = pcbnew.FOOTPRINT(b)
    f.SetReference("CASE")
    f.Reference().SetVisible(False)
    f.Value().SetVisible(False)
    f.SetPosition(P(0, 0))
    f.SetAttributes(pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES | pcbnew.FP_BOARD_ONLY)
    for part, dz, op in models:
        m = pcbnew.FP_3DMODEL()
        m.m_Filename = "%s/case/case30_%s.step" % (WORK, part)
        m.m_Offset = pcbnew.VECTOR3D(0, 0, dz)
        m.m_Opacity = op
        f.Add3DModel(m)
    b.Add(f)
    path = "%s%s/%s.kicad_pcb" % (K10, WORK, name)
    pcbnew.SaveBoard(path, b)
    return "%s/%s.kicad_pcb" % (WORK, name)


def render(pcb, png, w, h, extra):
    cmd = ["chroot", K10, "/usr/bin/kicad-cli", "pcb", "render", "-o", "%s/%s" % (WORK, png), "-w", str(w), "-h", str(h),
           "--quality", "high", "--background", "opaque"] + extra + [pcb]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    os.makedirs(OUT, exist_ok=True)
    os.replace("%s%s/%s" % (K10, WORK, png), os.path.join(OUT, png))
    print(png, r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:])


if __name__ == "__main__":
    import sys
    only = sys.argv[1:]
    closed = [(p, 0.0, 0.45 if p.startswith("window") else 1.0) for p in PARTS]
    if only == ["exploded"]:
        closed = None
    if closed:
        pcb = board_with(closed, "case_closed")
        render(pcb, "case30_closed_iso.png", 1800, 1400, ["--rotate", "-40,0,-30", "--perspective", "--zoom", "0.85"])
        render(pcb, "case30_closed_top.png", 1300, 1900, ["--side", "top", "--zoom", "0.95"])
        render(pcb, "case30_bottom.png", 1300, 1900, ["--side", "bottom", "--zoom", "0.95"])
        see = [(p, 0.0, 0.25 if p in ("lid",) or p.startswith("window") else 1.0) for p in PARTS]
        pcb = board_with(see, "case_xray")
        render(pcb, "case30_xray_iso.png", 1800, 1400, ["--rotate", "-40,0,-30", "--perspective", "--zoom", "0.85"])
    exploded = [("tray", 0.0, 1.0), ("lock_strip", 0.0, 1.0), ("jack_seal", 0.0, 1.0), ("keypad", 16.0, 1.0),
                ("lid", 34.0, 1.0), ("window_display", 42.0, 0.5), ("window_xmos", 42.0, 0.5), ("window_led", 42.0, 0.5)]
    pcb = board_with(exploded, "case_exploded")
    render(pcb, "case30_exploded.png", 1800, 1700, ["--rotate", "-64,0,-35", "--perspective", "--zoom", "0.62"])
