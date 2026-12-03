"""docs/copper_layers.png: the four copper layers side by side (copper in colour, gaps white).
With --site: the dark gold version for site/img/copper-layers.jpg."""
import sys
SITE = "--site" in sys.argv
import os, subprocess
from PIL import Image, ImageDraw, ImageFont, ImageOps
from design2 import PROJECT
PRJ = "/home/claude/" + PROJECT
PCB = os.path.join(PRJ, PROJECT + ".kicad_pcb")
LAYERS = [("F.Cu", "Top: traces + GND pour", (200, 50, 50)),
          ("In1.Cu", "Inner 1: solid ground", (125, 200, 125)),
          ("In2.Cu", "Inner 2: ground, 0.9 V core, 5 V paths", (205, 125, 45)),
          ("B.Cu", "Bottom: traces + GND pour", (75, 125, 195))]
if SITE:
    LAYERS = [(l, t, c) for (l, t, _), c in zip(LAYERS, [(176, 146, 80), (84, 74, 44), (108, 94, 56), (122, 104, 60)])]
BG = (19, 28, 25) if SITE else (255, 255, 255)
INK = (212, 173, 90) if SITE else (20, 20, 20)
W, PAD, TOP = 480, 14, 40
panels = []
for lay, title, col in LAYERS:
    svg, png = "/tmp/_cl.svg", "/tmp/_cl.png"
    subprocess.run(["kicad-cli", "pcb", "export", "svg", "--layers", lay + ",Edge.Cuts", "--black-and-white",
                    "--exclude-drawing-sheet", "--page-size-mode", "2", "-o", svg, PCB], check=True, capture_output=True)
    subprocess.run(["rsvg-convert", "-w", str(W), "-b", "white", svg, "-o", png], check=True)
    g = Image.open(png).convert("L")
    ink = g.point(lambda v: 255 if v < 128 else 0)
    im = Image.new("RGB", g.size, BG)
    im.paste(col, mask=ink)
    panels.append((title, im))
H = max(p.size[1] for _, p in panels)
out = Image.new("RGB", (len(panels) * (W + PAD) + PAD, H + TOP + PAD), BG)
d = ImageDraw.Draw(out)
try:
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 20)
except OSError:
    font = ImageFont.load_default()
for i, (title, im) in enumerate(panels):
    x = PAD + i * (W + PAD)
    d.text((x, 8), title, fill=INK, font=font)
    out.paste(im, (x, TOP))
if SITE:
    out = out.resize((1600, round(1600 * out.size[1] / out.size[0])), Image.LANCZOS)
    out.save(os.path.join(PRJ, "site", "img", "copper-layers.jpg"), quality=88)
else:
    out.save(os.path.join(PRJ, "docs", "copper_layers.png"))
print("copper layers image", out.size)
