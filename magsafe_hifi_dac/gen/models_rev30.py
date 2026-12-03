"""Rev 3.0: 3D models of the new parts KiCad's library has no model for (or the mirror lacks).

Simple CadQuery bodies at the package's outline dimensions, coloured, origin = footprint origin, so
the renders and the case check have the right volumes. They are not vendor models.
  - Amphenol 124019772112A USB-C, IPX8: body behind the board edge, rubber seal flange at the edge,
    metal nose past it (fab outline of the footprint), mouth 8.34 x 2.56 at 1.5 mm centre height
  - PJ-31060-I 4-pole jack: 6.2 x 12 x 5.0 body, 5 mm barrel 2 mm long, 3.6 mm bore at 2.5 mm
  - CK KSC741J sealed key: 6.2 x 6.2 base 2.0 high, 3.8 mm round plunger to 4.3 mm (DigiKey: actuator
    4.30 mm off the board, 0.4 mm travel, 390 gf)
  - TI WQFN-20 3 x 3 x 0.75: the library's UQFN-20 3 x 3 model (same body, 0.15 mm bigger pad)
python3 models_rev30.py"""
import os, shutil
import cadquery as cq

OUT = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.3dshapes"
SRC = "/tmp/claude-0/-home-claude/99f60812-9ac3-5898-a8ad-0e3537ec33f4/scratchpad/models30"
METAL, RUBBER, BLACK, PLASTIC = (cq.Color(0.78, 0.78, 0.8), cq.Color(0.12, 0.12, 0.13), cq.Color(0.08, 0.08, 0.08),
                                 cq.Color(0.2, 0.2, 0.22))


def save(assy, name):
    path = os.path.join(OUT, name + ".step")
    assy.save(path, exportType="STEP")
    print("wrote", path, os.path.getsize(path))


# KiCad footprint axes: x right, y down (towards the board edge for the USB-C); CadQuery y up, so the
# footprint's +y is -y here
def usb_c():
    body = cq.Workplane("XY").box(9.5, 5.9, 3.2, centered=(True, True, False)).translate((0, (4.325 - 1.575) / 2 - 0.0, 0))
    body = cq.Workplane("XY").center(0, -(-4.325 + 1.575) / 2).rect(9.5, 5.9).extrude(3.2)
    body = body.translate((0, 0, 0))
    body = body.edges("|Y").fillet(0.4)
    flange = (cq.Workplane("XZ", origin=(0, -1.575, 1.55)).rect(9.85, 3.6).extrude(1.6)
              .edges("|Y").fillet(1.0))
    nose = (cq.Workplane("XZ", origin=(0, -3.175, 1.5)).rect(8.94, 3.26).extrude(1.15)
            .edges("|Y").fillet(1.5))
    mouth = cq.Workplane("XZ", origin=(0, -4.4, 1.5)).rect(8.34, 2.56).extrude(-6.0).edges("|Y").fillet(1.2)
    tongue = cq.Workplane("XZ", origin=(0, -4.0, 1.5)).rect(6.6, 0.7).extrude(-5.0)
    a = cq.Assembly()
    a.add(body.cut(mouth), name="body", color=METAL)
    a.add(flange.cut(mouth), name="seal", color=RUBBER)
    a.add(nose.cut(mouth), name="nose", color=METAL)
    a.add(tongue, name="tongue", color=BLACK)
    save(a, "USB_C_Receptacle_Amphenol_124019772112A")


def jack():
    # footprint: body x +-3.1, y -7.15 .. 4.85; barrel x +-2.5, y -9.15 .. -7.15 (mouth at -y in KiCad)
    body = cq.Workplane("XY").center(0, -(-7.15 + 4.85) / 2).rect(6.2, 12.0).extrude(5.0).edges("|Z").fillet(0.3)
    barrel = cq.Workplane("XZ", origin=(0, 9.15, 2.5)).circle(2.5).extrude(2.0)
    bore = cq.Workplane("XZ", origin=(0, 9.3, 2.5)).circle(1.8).extrude(11.0)
    a = cq.Assembly()
    a.add(body.cut(bore), name="body", color=BLACK)
    a.add(barrel.cut(bore), name="barrel", color=PLASTIC)
    save(a, "Jack_3.5mm_PJ31060-I_Horizontal")


def ksc7():
    base = cq.Workplane("XY").rect(6.2, 6.2).extrude(2.0).edges("|Z").fillet(0.3)
    lid = cq.Workplane("XY", origin=(0, 0, 1.6)).rect(6.0, 6.0).extrude(0.4)
    plunger = cq.Workplane("XY", origin=(0, 0, 2.0)).circle(1.9).extrude(2.3).faces(">Z").edges().fillet(0.3)
    a = cq.Assembly()
    a.add(base.cut(lid), name="base", color=BLACK)
    a.add(lid, name="cover", color=METAL)
    a.add(plunger, name="plunger", color=RUBBER)
    save(a, "SW_push_1P1T_NO_CK_KSC7xxJxxx")


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    usb_c()
    jack()
    ksc7()
    src = os.path.join(SRC, "UQFN-20-1EP_3x3mm_P0.4mm_EP1.85x1.85mm.step")   # KiCad's kicad-packages3D
    if os.path.exists(src):
        shutil.copy(src, os.path.join(OUT, "WQFN-20-1EP_3x3mm_P0.4mm_EP1.7x1.7mm.step"))
    print("WQFN-20 <- UQFN-20 model")
