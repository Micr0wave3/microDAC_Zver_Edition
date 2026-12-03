"""Rev 3.1: does the board still fit the rev 3.0 case? (The case itself is not touched.)

Exports the populated board to STEP with KiCad 10 and measures how much of each case part (read
from the case's own STEP files) overlaps the board and its parts, against the same measurement for
the rev 3.0 board. The intended contacts (USB-C seal flanges, keypad skirt, jack seal) show up in
both; anything new would show as a larger number.
python3 rev31_casecheck.py"""
import os, subprocess, shutil
import cadquery as cq

K10, WORK = "/opt/k10", "/root/e"
CASE = "/home/claude/magsafe_hifi_dac/case"
PCB_T = 1.6
PARTS = ["tray", "lid", "keypad", "jack_seal", "lock_strip", "jack_cap", "window_display", "window_xmos", "window_led"]
shutil.copy("/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb", K10 + WORK + "/magsafe_hifi_dac.kicad_pcb")
subprocess.run(["chroot", K10, "/usr/bin/kicad-cli", "pcb", "export", "step", "-f", "--subst-models",
                "--user-origin", "100x50mm", "-o", WORK + "/board31.step", WORK + "/magsafe_hifi_dac.kicad_pcb"],
               check=True, capture_output=True)


def overlap(board_step):
    board = cq.importers.importStep(board_step).translate((0, 0, -PCB_T)).val()
    res = {}
    for name in PARTS:
        ps = cq.importers.importStep(os.path.join(CASE, "case30_%s.step" % name)).val()
        v = 0.0
        for s in board.Solids():
            b1, b2 = s.BoundingBox(), ps.BoundingBox()
            if b1.xmax < b2.xmin or b2.xmax < b1.xmin or b1.ymax < b2.ymin or b2.ymax < b1.ymin \
                    or b1.zmax < b2.zmin or b2.zmax < b1.zmin:
                continue
            try:
                v += ps.intersect(s).Volume()
            except Exception:
                pass
        res[name] = round(v, 3)
    return res


old = overlap(K10 + WORK + "/board30.step")
new = overlap(K10 + WORK + "/board31.step")
print("%-15s %10s %10s" % ("case part", "rev 3.0", "rev 3.1"))
for k in PARTS:
    print("%-15s %10.3f %10.3f%s" % (k, old[k], new[k], "" if new[k] <= old[k] + 0.01 else "   <-- more"))
bb = cq.importers.importStep(K10 + WORK + "/board31.step").val().BoundingBox()
print("board 3.1 STEP height above the board: %.2f mm" % (bb.zmax - PCB_T))
