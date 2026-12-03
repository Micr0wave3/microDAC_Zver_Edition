"""Fabrication outputs, BOM, previews."""
import os, sys, subprocess, csv, shutil
from collections import OrderedDict
from PIL import Image, ImageChops, ImageOps, ImageFilter
from design2 import PARTS, PROJECT

PRJ = "/home/claude/" + PROJECT
PCB = os.path.join(PRJ, PROJECT + ".kicad_pcb")
SCH = os.path.join(PRJ, PROJECT + ".kicad_sch")
FAB = os.path.join(PRJ, "fab")
DOC = os.path.join(PRJ, "docs")
for d in (FAB, DOC):
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)

def run(*a):
    r = subprocess.run(list(a), capture_output=True, text=True)
    if r.returncode:
        print(r.stdout, r.stderr)
    return r

# ---------------- fabrication
G = os.path.join(FAB, "gerbers")
os.makedirs(G)
run("kicad-cli", "pcb", "export", "gerbers", "-l",
    "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts", "--subtract-soldermask",
    "-o", G + "/", PCB)
run("kicad-cli", "pcb", "export", "drill", "--format", "excellon", "--excellon-separate-th",
    "--generate-map", "--map-format", "pdf", "-o", G + "/", PCB)
shutil.make_archive(os.path.join(FAB, PROJECT + "_gerbers"), "zip", G)
run("kicad-cli", "pcb", "export", "pos", "--side", "front", "--format", "csv", "--units", "mm",
    "--use-drill-file-origin", "-o", os.path.join(FAB, PROJECT + "_positions_top.csv"), PCB)

# ---------------- BOM
groups = OrderedDict()
for p in PARTS:
    if p["ref"].startswith("H"):
        continue
    key = (p["value"], p["fp"], p.get("mpn", ""), "")
    groups.setdefault(key, []).append(p)
def refkey(r):
    import re
    m = re.match(r"([A-Z]+)(\d+)", r)
    return (m.group(1), int(m.group(2)))
rows = []
for (val, fp, mpn, _), ps in groups.items():
    refs = sorted([p["ref"] for p in ps], key=refkey)
    descs = list(OrderedDict.fromkeys(p.get("desc", "") for p in ps))
    rows.append([", ".join(refs), len(refs), val, fp.split(":")[1], mpn, "; ".join(descs)])
rows.sort(key=lambda r: refkey(r[0].split(",")[0]))
with open(os.path.join(PRJ, PROJECT + "_BOM.csv"), "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["References", "Qty", "Value", "Footprint", "Part number / spec", "Notes"])
    w.writerows(rows)
    w.writerow([])
    w.writerow(["H1, H2, H3, H4", 4, "M2", "MountingHole_2.2mm_M2", "-", "Mounting holes (no part)"])

# ---------------- schematic PDF
run("kicad-cli", "sch", "export", "pdf", "-o", os.path.join(DOC, PROJECT + "_schematic.pdf"), SCH)
run("kicad-cli", "pcb", "export", "pdf", "-l", "F.Cu,F.SilkS,F.Fab,Edge.Cuts", "--include-border-title",
    "-o", os.path.join(DOC, PROJECT + "_assembly_top.pdf"), PCB)

# ---------------- realistic previews (composited from per-layer exports)
W = 1400
def layer_mask(layers, mirror=False):
    svg = "/tmp/_l.svg"; png = "/tmp/_l.png"
    args = ["kicad-cli", "pcb", "export", "svg", "--exclude-drawing-sheet", "--page-size-mode", "2",
            "--black-and-white", "-l", layers + ",Edge.Cuts", "-o", svg, PCB]
    if mirror:
        args.insert(5, "--mirror")
    run(*args)
    run("rsvg-convert", "-w", str(W), "-b", "white", svg, "-o", png)
    im = Image.open(png).convert("L")
    return ImageOps.invert(im).point(lambda v: 255 if v > 60 else 0)

def board_region(edge):
    # flood-fill outside of the outline to get the board area
    im = edge.copy()
    im = ImageOps.expand(im, border=2, fill=0)
    from PIL import ImageDraw
    ImageDraw.floodfill(im, (0, 0), 128)
    im = im.crop((2, 2, im.width - 2, im.height - 2))
    return im.point(lambda v: 0 if v == 128 else 255)

def render(side, out):
    mir = side == "B"
    edge = layer_mask("Edge.Cuts", mir) if False else None
    # Edge only
    svg = "/tmp/_e.svg"
    args = ["kicad-cli", "pcb", "export", "svg", "--exclude-drawing-sheet", "--page-size-mode", "2",
            "--black-and-white", "-l", "Edge.Cuts", "-o", svg, PCB]
    if mir:
        args.insert(5, "--mirror")
    run(*args)
    run("rsvg-convert", "-w", str(W), "-b", "white", svg, "-o", "/tmp/_e.png")
    edge = ImageOps.invert(Image.open("/tmp/_e.png").convert("L")).point(lambda v: 255 if v > 60 else 0)
    region = board_region(edge)
    cu = layer_mask(side + ".Cu", mir)
    mask = layer_mask(side + ".Mask", mir)
    silk = layer_mask(side + ".SilkS", mir)
    size = region.size
    cu, mask, silk = [m.resize(size) for m in (cu, mask, silk)]
    img = Image.new("RGB", size, (245, 245, 242))
    base = Image.new("RGB", size, (18, 82, 52))      # solder mask over bare FR4
    cu_col = Image.new("RGB", size, (34, 120, 72))   # mask over copper
    gold = Image.new("RGB", size, (214, 178, 92))    # exposed ENIG
    white = Image.new("RGB", size, (240, 240, 235))
    shadow = region.filter(ImageFilter.GaussianBlur(8)).point(lambda v: int(v * 0.35))
    img.paste((180, 180, 175), (6, 8), shadow) if False else None
    img.paste(base, (0, 0), region)
    region = region.filter(ImageFilter.MinFilter(7))
    img.paste(cu_col, (0, 0), ImageChops.multiply(cu, region))
    exposed = ImageChops.multiply(ImageChops.multiply(mask, cu), region)
    img.paste(gold, (0, 0), exposed)
    silk_vis = ImageChops.multiply(silk, ImageOps.invert(mask))
    img.paste(white, (0, 0), ImageChops.multiply(silk_vis, region))
    img.save(out)

render("F", os.path.join(DOC, "preview_top.png"))
render("B", os.path.join(DOC, "preview_bottom.png"))
subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "draw_outline.py")], check=True)
print("outputs done")
