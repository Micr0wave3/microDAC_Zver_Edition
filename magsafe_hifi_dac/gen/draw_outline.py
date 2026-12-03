"""Dimensioned top-view drawing of the board outline, the plug notch and the connectors."""
import pcbnew
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Polygon as MPoly, Rectangle, FancyBboxPatch
from pcblib import OX, OY, BW, BH, NW, NT, board_polygon

PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
OUT = "/home/claude/magsafe_hifi_dac/docs/outline_notch_usb.png"
b = pcbnew.LoadBoard(PCB)


def bb(ref):
    fp = b.FindFootprintByReference(ref)
    r = fp.GetBoundingBox(False, False)
    return (pcbnew.ToMM(r.GetLeft()) - OX, pcbnew.ToMM(r.GetTop()) - OY,
            pcbnew.ToMM(r.GetRight()) - OX, pcbnew.ToMM(r.GetBottom()) - OY)


fig, ax = plt.subplots(figsize=(8.2, 11))
ax.add_patch(MPoly(list(board_polygon(0).exterior.coords), closed=True, fc="#cfe3d4", ec="#1d4d2e", lw=2.5))
for ref, label, fc in [("J2", "3.5 mm\nTRRS\njack", "#777"), ("J1", "USB-C\nphone\nIPX8", "#bbb"),
                       ("J4", "USB-C\ncharger\nIPX8", "#bbb"),
                       ("U9", "XU316", "#333"), ("U13", "CS43131", "#333")]:
    x0, y0, x1, y1 = bb(ref)
    ax.add_patch(Rectangle((x0, y0), x1 - x0, y1 - y0, fc=fc, ec="k", lw=1.2))
    if ref in ("U9", "U13"):
        ax.text((x0 + x1) / 2, y0 - 1.2, label, ha="center", va="bottom", fontsize=11)
    else:
        ax.text((x0 + x1) / 2, (y0 + y1) / 2, label, ha="center", va="center", fontsize=11,
                color="white" if ref == "J2" else "black")
jx0, _, jx1, jy1 = bb("J2")
# jack nose (overhangs the board edge by 2.5 mm, per the CUI drawing), then the 9 x 35 mm plug body
px, py = (jx0 + jx1) / 2, NT + 2.5
ax.add_patch(Rectangle((px - 2.55, NT), 5.1, 2.5, fc="#aaa", ec="k", lw=1))
ax.add_patch(FancyBboxPatch((px - 4.5, py), 9.0, 35.0, boxstyle="round,pad=0,rounding_size=1",
                            fc="#f2c4c4", ec="#c98585", lw=1.5))
ax.text(px, py + 17.5, "plug\n9 × 35 mm", rotation=90, ha="center", va="center", color="#8a2b2b", fontsize=11)


def dim(p0, p1, text, off, vertical=False):
    ax.annotate("", p0, p1, arrowprops=dict(arrowstyle="<->", color="#112", lw=1.2))
    mx, my = (p0[0] + p1[0]) / 2, (p0[1] + p1[1]) / 2
    ax.text(mx + (off if vertical else 0), my + (0 if vertical else off), text, ha="center", va="center",
            fontsize=11, color="#112", backgroundcolor="none")


dim((0, -3), (BW, -3), "", 0)
ax.text(BW / 2 - 8, -4.6, "64 mm", ha="center", va="center", fontsize=11, color="#112")
dim((BW + 3, 0), (BW + 3, BH), "", 0, vertical=True)
ax.text(BW + 5.5, BH / 2, "95 mm", ha="center", va="center", fontsize=11, color="#112")
dim((-3, NT), (-3, BH), "", 0, vertical=True)
ax.text(-6.5, (NT + BH) / 2, "%g mm" % (BH - NT), ha="center", va="center", fontsize=11, color="#112")
dim((0, BH + 3), (NW, BH + 3), "", 0)
ax.text(NW / 2, BH + 4.8, "%g mm" % NW, ha="center", va="center", fontsize=11, color="#112")
ax.plot([BW / 2, BW / 2], [-1.5, BH + 4], ls="--", color="#555", lw=1)
# phone and charger sockets: centre to centre
c1 = (bb("J1")[0] + bb("J1")[2]) / 2; c4 = (bb("J4")[0] + bb("J4")[2]) / 2
dim((c4, BH + 3), (c1, BH + 3), "", 0)
ax.text((c1 + c4) / 2, BH + 4.8, "%.0f mm" % (c1 - c4), ha="center", va="center", fontsize=11, color="#112")
ax.text(BW / 2 + 0.8, 2.5, "board centre x = %g mm" % (BW / 2), fontsize=10, color="#333")
ax.set_xlim(-9, BW + 9); ax.set_ylim(BH + 7, -7)
ax.set_aspect("equal"); ax.axis("off")
ax.set_title("Rev 3.0 outline: plug notch, 4-pole jack, sealed phone and charger USB-C (top view)", fontsize=13)
fig.savefig(OUT, dpi=110, bbox_inches="tight")
print("wrote", OUT)
