"""Schematic for the hi-fi revision."""
import os, sys
from schlib import Sheet, build_symbol
from sexp import S, Sym, dump
from design2 import PARTS, BY_REF, PROJECT, TITLE, REV, DATE

OUT = "/home/claude/" + PROJECT
os.makedirs(OUT, exist_ok=True)

# ------------------------------------------------------------------ custom symbols
PW, IN, OU, BI, PA, NC = "power_in", "input", "output", "bidirectional", "passive", "no_connect"
xu_left = [("4", "VDD", PW), ("12", "VDD", PW), ("19", "VDD", PW), ("27", "VDD", PW), ("34", "VDD", PW),
           ("42", "VDD", PW), ("49", "VDD", PW), ("57", "VDD", PW), ("61", "VDD_PAD", PW), ("62", "VDD_PAD", PW),
           ("63", "VDD_PAD", PW), ("64", "VDD_PAD", PW), None,
           ("8", "VDDIOL", PW), ("38", "VDDIOR", PW), ("52", "VDDIOT", PW), ("17", "VDDIOB18", PW),
           ("26", "VDDIOB18", PW), ("31", "USB_VDD18", PW), ("30", "USB_VDD33", PW), ("22", "PLL_AVDD", PW), None,
           ("16", "XIN", IN), ("15", "XOUT", OU), ("21", "RST_N", IN), ("24", "TCK", IN), ("23", "TMS", IN),
           ("18", "TDI", IN), ("20", "TDO", OU), ("25", "NC", NC), None,
           ("29", "USB_DP", BI), ("28", "USB_DM", BI)]
t0 = [("6", "X0D00"), ("3", "X0D01"), ("59", "X0D04"), ("1", "X0D05"), ("60", "X0D06"), ("2", "X0D07"),
      ("5", "X0D10"), ("7", "X0D11"), ("40", "X0D29"), ("54", "X0D30"), ("55", "X0D31"), ("56", "X0D32"),
      ("58", "X0D33"), ("41", "X0D35"), ("43", "X0D36"), ("44", "X0D37"), ("45", "X0D38"), ("47", "X0D39"),
      ("46", "X0D40"), ("50", "X0D41"), ("48", "X0D42"), ("51", "X0D43")]
t1 = [("9", "X1D00"), ("10", "X1D01"), ("11", "X1D09"), ("13", "X1D10"), ("14", "X1D11"), ("32", "X1D13"),
      ("33", "X1D16"), ("35", "X1D17"), ("36", "X1D18"), ("37", "X1D19"), ("39", "X1D22"), ("53", "X1D34")]
xu_right = [(n, nm, BI) for n, nm in t0] + [None] + [(n, nm, BI) for n, nm in t1]
XU = build_symbol("XU316-1024-QF60A", "U", "XU316-1024-QF60A", PROJECT + ":XMOS_QFN-60_7x7mm_P0.4mm_5EP",
                  xu_left, xu_right, bottom=[("65", "GND", PW)], width=30.48,
                  description="XMOS xcore.ai 16-core, USB 2.0 HS PHY, QFN-60 7x7 0.4 mm, 1.8 V I/O",
                  datasheet="https://www.xmos.com/documentation/XM-014034-PC/html/rst/XU316-1024-QF60A.html",
                  keywords="xmos xcore usb audio")
cs_left = [("7", "VA", PW), ("4", "VD", PW), ("31", "VL", PW), ("25", "VCP", PW), ("26", "VP", PW), None,
           ("5", "FILT+", PA), ("6", "FILT-", PA), ("9", "-VA", "power_out"), ("10", "FLYP_VA", PA),
           ("11", "FLYN_VA", PA), None,
           ("21", "VCP_FILT+", "power_out"), ("18", "VCP_FILT-", "power_out"), ("24", "FLYP_VCP", PA),
           ("23", "FLYC_VCP", PA), ("20", "FLYN_VCP", PA)]
cs_right = [("1", "SCL", IN), ("39", "SDA", BI), ("30", "ADR", IN), ("28", "~{RESET}", IN), ("27", "~{INT}", "open_collector"), None,
            ("37", "XTI/MCLK", IN), ("36", "XTO", OU), ("33", "CLKOUT", OU), None,
            ("34", "SCLK1", IN), ("38", "LRCK1", IN), ("2", "SDIN1", IN), ("40", "DSDA/SDIN2", IN),
            ("29", "DSDB/LRCK2", BI), ("32", "DSDCLK/SCLK2", BI), ("3", "TSO", PA), None,
            ("14", "HPOUTA", OU), ("16", "HPOUTB", OU), ("13", "HPREFA", IN), ("17", "HPREFB", IN),
            ("12", "HPINA", IN), ("15", "HPINB", IN), ("22", "HP_DETECT", IN)]
CS = build_symbol("CS43131", "U", "CS43131", "Package_DFN_QFN:QFN-40-1EP_5x5mm_P0.4mm_EP3.6x3.6mm_ThermalVias",
                  cs_left, cs_right, bottom=[("8", "GNDA", PW), ("19", "GNDCP", PW), ("35", "GNDD", PW), ("41", "EP", PA)],
                  width=25.4, description="Cirrus Logic 130 dB 32-bit DAC with ground-centred headphone amplifier, QFN-40",
                  keywords="dac headphone cirrus")
MUX = build_symbol("74LVC1G157", "U", "74LVC1G157", "Package_TO_SOT_SMD:SOT-23-6",
                   [("3", "A", IN), ("1", "B", IN), ("6", "S", IN)], [None, ("4", "Y", OU)],
                   bottom=[("2", "GND", PW)], top=[("5", "VCC", PW)], width=10.16,
                   description="Single 2-input multiplexer, Y = S ? B : A", keywords="mux logic")
# pins this design ties to GND as TI's unused-pin table asks are drawn passive, so ERC doesn't read
# a grounded open-drain or I/O pin as a driver fight with the GND power flag
TIE = "passive"
PD = build_symbol("TPS25751S", "U", "TPS25751S", "Package_DFN_QFN:Texas_RSN_WQFN-32-1EP_4x4mm_P0.4mm_EP2.8x2.8mm",
                  [("32", "VIN_3V3", PW), ("1", "LDO_3V3", "power_out"), ("4", "LDO_1V5", "power_out"), None,
                   ("28", "PP5V", PA), ("29", "PP5V", PA), None, ("26", "VBUS", PA), ("27", "VBUS", PA), None,
                   ("19", "VSYS", IN), ("20", "GATE_VSYS", OU), ("21", "GATE_VBUS", OU)],
                  [("24", "CC1", BI), ("25", "CC2", BI), None, ("8", "I2Ct_SDA", BI), ("9", "I2Ct_SCL", IN),
                   ("10", "I2Ct_IRQ", TIE), ("15", "I2Cc_SDA", TIE), ("16", "I2Cc_SCL", TIE),
                   ("17", "I2Cc_IRQ", "open_collector"), None, ("2", "ADCIN1", IN), ("3", "ADCIN2", IN), None,
                   ("5", "GPIO0/LD1", TIE), ("6", "GPIO1", BI), ("7", "GPIO2/LD2", TIE), ("18", "GPIO3", TIE),
                   ("22", "GPIO4/USB_P", TIE), ("23", "GPIO5/USB_N", TIE), ("31", "GPIO6", TIE), ("30", "GPIO7", TIE),
                   ("13", "GPIO11", TIE)],
                  bottom=[("11", "GND", PW), ("12", "GND", PW), ("14", "GND", PW), ("33", "EP", PW)], width=27.94,
                  description="TI USB Type-C / USB PD controller, 5 V 3 A source switch, external sink path, VQFN-32 4x4",
                  datasheet="https://www.ti.com/lit/gpn/TPS25751", keywords="usb-c pd controller drp")
EXP = build_symbol("TCA6408A", "U", "TCA6408A", "Package_SO:TSSOP-16_4.4x5mm_P0.65mm",
                   [("1", "VCCI", PW), ("16", "VCCP", PW), None, ("14", "SCL", IN), ("15", "SDA", BI),
                    ("13", "~{INT}", "open_collector"), ("3", "~{RESET}", IN), ("2", "ADDR", IN)],
                   [("4", "P0", BI), ("5", "P1", BI), ("6", "P2", BI), ("7", "P3", BI), ("9", "P4", BI),
                    ("10", "P5", BI), ("11", "P6", BI), ("12", "P7", BI)],
                   bottom=[("8", "GND", PW)], width=17.78,
                   description="TI 8-bit I2C I/O expander, separate I2C (VCCI) and port (VCCP) supplies, TSSOP-16",
                   datasheet="https://www.ti.com/lit/gpn/TCA6408A", keywords="i2c gpio expander")
LEDDRV = build_symbol("IS31FL3737B", "U", "IS31FL3737B", "Package_DFN_QFN:QFN-40-1EP_5x5mm_P0.4mm_EP3.6x3.6mm_ThermalVias",
                      [("32", "VIO", PW), ("31", "VCC", PW), ("19", "PVCC", PW), ("26", "PVCC", PW),
                       None, ("34", "SDA", BI), ("35", "SCL", IN), ("38", "SDB", IN), ("37", "~{INTB}", "open_collector"),
                       ("39", "IICRST", IN), ("33", "SYNC", BI), ("36", "ADDR", IN), None, ("30", "ISET", PA)],
                      [(str(n), "CS%d" % (i + 1), OU) for i, n in enumerate([15, 16, 17, 18, 20, 21, 22, 23, 24, 25, 27, 28])] +
                      [None] +
                      [(str(n), "SW%d" % (i + 1), PA) for i, n in enumerate([1, 2, 3, 5, 6, 7, 8, 9, 10, 12, 13, 14])],
                      bottom=[("40", "GND", PW), ("4", "PGND", PW), ("11", "PGND", PW), ("29", "AGND", PW), ("41", "EP", PW)],
                      width=22.86,
                      description="Lumissil 12 x 12 dot matrix LED driver, I2C, 8-bit PWM per dot, 1.8-5.5 V logic (VIO), QFN-40 5x5",
                      datasheet="https://www.lcsc.com/product-detail/C2940515.html", keywords="led matrix driver i2c")
ADC = build_symbol("TLV320ADC3120", "U", "TLV320ADC3120", "Package_DFN_QFN:WQFN-20-1EP_3x3mm_P0.4mm_EP1.7x1.7mm",
                   [("16", "AVDD", PW), ("9", "IOVDD", PW), None, ("17", "AREG", "power_out"), ("14", "DREG", "power_out"),
                    ("18", "VREF", PA), ("19", "MICBIAS/GPI2", "power_out"), None,
                    ("1", "IN1P", IN), ("2", "IN1M", IN), ("3", "IN2P/GPI1", IN), ("4", "IN2M/GPO1", IN)],
                   [("12", "SDA", BI), ("13", "SCL", IN), None, ("7", "BCLK", IN), ("8", "FSYNC", IN),
                    ("6", "SDOUT", OU), None, ("11", "GPIO1", BI)],
                   bottom=[("5", "VSS", PW), ("10", "VSS", PW), ("15", "VSS", PW), ("20", "VSS", PW), ("21", "EP", PW)],
                   width=20.32,
                   description="TI 2-channel 768 kHz audio ADC, 106 dB, programmable mic bias, I2S/TDM target, I2C, WQFN-20 3x3",
                   datasheet="https://www.ti.com/lit/gpn/TLV320ADC3120", keywords="adc audio microphone")
CUSTOM = {"XU316-1024-QF60A": XU, "CS43131": CS, "74LVC1G157": MUX, "TPS25751S": PD, "TCA6408A": EXP, "IS31FL3737B": LEDDRV,
          "TLV320ADC3120": ADC}

sh = Sheet(PROJECT, CUSTOM, power_nets=("GND",), uuid_salt="v2-")

def snap(v):
    return round(round(v / 2.54) * 2.54, 2)

def place(ref, x, y, r=0, **kw):
    return sh.place(BY_REF[ref], snap(x), snap(y), r, **kw)

def grid(refs, x0, y0, dx=12.7, dy=40.64, cols=8):
    for i, ref in enumerate(refs):
        place(ref, x0 + (i % cols) * dx, y0 + (i // cols) * dy)

def H(t, x, y):
    sh.text(t, x, y, size=3.0)

# ------------------------------------------------------------------ USB input
H("USB-C TO PHONE (USB 2.0 High Speed)", 20, 25)
place("J1", 45.72, 76.2, ref_at=(38.1, 48.26, "left"), val_at=(38.1, 50.8, "left"))
place("U1", 116.84, 66.04, ref_at=(119.38, 58.42, "left"), val_at=(119.38, 60.96, "left"))
grid(["C1"], 93.98, 106.68)
place("FB1", 93.98, 48.26, r=90, stub=5.08, ref_at=(93.98, 44.45, ""), val_at=(93.98, 52.07, ""))

# ------------------------------------------------------------------ power
H("POWER  (5 V from the phone or the charger)", 150, 25)
place("U2", 167.64, 60.96, ref_at=(162.56, 53.34, "left"), val_at=(162.56, 68.58, "left"))
grid(["L1", "R3", "R4", "C2", "C3"], 190.5, 55.88)
place("U3", 167.64, 109.22, ref_at=(162.56, 101.6, "left"), val_at=(162.56, 116.84, "left"))
grid(["L2", "R5", "R6", "C4", "C5"], 190.5, 104.14)
place("U4", 266.7, 60.96, ref_at=(261.62, 53.34, "left"), val_at=(261.62, 68.58, "left"))
grid(["C6", "C7"], 287.02, 55.88)
place("U5", 266.7, 109.22, ref_at=(261.62, 101.6, "left"), val_at=(261.62, 116.84, "left"))
grid(["C8", "C9"], 287.02, 104.14)

H("LOW-NOISE ANALOG SUPPLIES (TPS7A20, 7 uVrms)", 330, 25)
for i, (u, refs) in enumerate([("U6", ["C11", "C12"]), ("U7", ["C14", "C15"]), ("U8", ["C17", "C18"])]):
    x0 = 350 + (i % 2) * 120
    y0 = 63.5 + (i // 2) * 50.8
    place(u, x0, y0, ref_at=(x0 - 7.62, y0 - 10.16, "left"), val_at=(x0 - 7.62, y0 + 13.97, "left"))
    grid(refs, x0 + 33.02, y0 - 5.08)

# ------------------------------------------------------------------ XMOS
H("XMOS XU316 USB AUDIO ENGINE (QF60A, 1.8 V I/O)", 20, 150)
place("U9", 96.52, 254.0, ref_at=(81.28, 205.74, "left"), val_at=(81.28, 302.26, "left"))
grid(["C21"] + ["C%d" % i for i in range(22, 31)] + ["C31", "C32", "C33", "C34", "C35", "C36", "C37", "C38", "FB2"],
     175.26, 172.72, dx=12.7, dy=40.64, cols=7)
grid(["Y1", "R10", "R11", "C19", "C20", "R12", "C39"], 175.26, 304.8, dx=12.7)
place("U10", 233.68, 355.6, ref_at=(228.6, 340.36, "left"), val_at=(228.6, 370.84, "left"))
grid(["R13", "C40"], 271.78, 350.52)
place("J3", 289.56, 200.66, ref_at=(284.48, 185.42, "left"), val_at=(284.48, 218.44, "left"))
grid(["R14", "R15", "R16", "R17", "R18", "R19", "R20", "R21"], 266.7, 241.3, dx=12.7, cols=4)

# ------------------------------------------------------------------ clocks
H("AUDIO MASTER CLOCKS", 330, 150)
place("X1", 350.52, 182.88, ref_at=(345.44, 172.72, "left"), val_at=(345.44, 193.04, "left"))
place("X2", 350.52, 218.44, ref_at=(345.44, 208.28, "left"), val_at=(345.44, 228.6, "left"))
place("U11", 393.7, 175.26, ref_at=(388.62, 162.56, "left"), val_at=(388.62, 187.96, "left"))
place("U12", 396.24, 215.9, ref_at=(388.62, 203.2, "left"), val_at=(388.62, 231.14, "left"))
grid(["R22", "R23", "R24", "R25", "C41", "C42", "C43", "C44", "R26"], 340.36, 254.0, dx=12.7)

# ------------------------------------------------------------------ DAC
H("CS43131 DAC + HEADPHONE AMP", 455, 150)
place("U13", 500.38, 236.22, ref_at=(487.68, 200.66, "left"), val_at=(487.68, 278.13, "left"))
place("J2", 568.96, 182.88, ref_at=(561.34, 175.26, "left"), val_at=(561.34, 190.5, "left"))
grid(["C45", "C92", "C46", "C93"] + ["C%d" % i for i in range(47, 62)] + ["FB3"], 452.12, 304.8, dx=12.7, cols=10)

# ------------------------------------------------------------------ media buttons
H("MEDIA BUTTONS (USB HID)", 388, 334)
grid(["R27", "R28", "R29", "R30", "R31"], 393.7, 342.9, dx=12.7, cols=5)
for i, ref in enumerate(["SW1", "SW2", "SW3", "SW4", "SW5"]):
    place(ref, 393.7 + i * 12.7, 375.92, r=90)

# ------------------------------------------------------------------ charge-through (rev 2.4)
H("CHARGE-THROUGH: USB-C CHARGER IN, PHONE CHARGED WHILE PLAYING (TPS25751S)", 610, 25)
place("J4", 635, 76.2, ref_at=(627.38, 48.26, "left"), val_at=(627.38, 50.8, "left"))
place("U14", 726.44, 88.9, ref_at=(706.12, 50.8, "left"), val_at=(706.12, 134.62, "left"))
place("Q1", 629.92, 160.02, ref_at=(624.84, 151.13, "left"), val_at=(624.84, 168.91, "left"))
place("Q2", 660.4, 160.02, ref_at=(655.32, 151.13, "left"), val_at=(655.32, 168.91, "left"))
grid(["R1", "R2", "R32", "R33", "R34", "R35", "R36"], 782.32, 50.8, dx=12.7, cols=4)
for i, ref in enumerate(["D1", "D2", "D3", "D4"]):
    place(ref, 782.32 + i * 15.24, 132.08, r=270)
grid(["C62", "C63", "C64", "C65", "C66", "C67", "C68", "C69", "C71", "C72", "C73"], 690.88, 160.02, dx=12.7, cols=8)

# ------------------------------------------------------------------ status LED (rev 2.4)
H("STATUS LEDS (I2C expander: red, green, blue)", 610, 230)
place("U15", 645.16, 271.78, ref_at=(632.46, 251.46, "left"), val_at=(632.46, 294.64, "left"))
for i, ref in enumerate(["D7", "D89", "D90"]):
    place(ref, 685.8 + i * 20.32, 271.78, r=270)
grid(["R37", "R38", "R39", "R40", "C74", "C75"], 744.22, 256.54, dx=12.7, cols=6)

# ------------------------------------------------------------------ jack detect + ESD (rev 2.4)
H("HEADPHONE PLUG DETECT + OUTPUT ESD", 610, 330)
place("R41", 627.38, 350.52)
for i, ref in enumerate(["D5", "D6"]):
    place(ref, 645.16 + i * 17.78, 350.52, r=270)

# ------------------------------------------------------------------ spectrum display (rev 2.5)
H("SPECTRUM DISPLAY: 10 BANDS x 8 LEVELS (IS31FL3737B, I2C 0x50)", 20, 418)
place("U16", 66.04, 482.6, ref_at=(50.8, 441.96, "left"), val_at=(50.8, 525.78, "left"))
grid(["R42", "C76", "C77", "C78", "C79", "R43", "R44"], 25.4, 546.1, dx=12.7, cols=7)
for i in range(80):
    b_, l_ = divmod(i, 8)
    place("D%d" % (8 + i), 139.7 + l_ * 15.24, 431.8 + b_ * 15.24, r=270)

# ------------------------------------------------------------------ headset mic ADC (rev 3.0)
H("HEADSET MIC + INLINE REMOTE (TLV320ADC3120, USB mic input)", 300, 418)
place("U17", 345.44, 482.6, ref_at=(332.74, 452.12, "left"), val_at=(332.74, 515.62, "left"))
grid(["R45", "C80", "C81", "R46", "D88"], 403.86, 444.5, dx=12.7, cols=8)
grid(["C83", "C85", "C86", "C88", "C90", "C91"], 403.86, 500.38, dx=12.7, cols=9)

# ------------------------------------------------------------------ mechanical
for i in range(4):
    place("H%d" % (i + 1), 330 + i * 15.24, 350.52, ref_at=(330 + i * 15.24 - 2.54, 345.44, "left"),
          val_at=(330 + i * 15.24 - 2.54, 358.14, "left"))

# ------------------------------------------------------------------ flags + notes
# power flags only on rails no power-output pin drives (the LDO outputs U4-U8 already count as drivers)
rails = ["GND", "VBUS_PHONE", "VBUS_CHG", "VSYS", "+5V", "+1V8_D", "+0V9", "+1V8_DAC", "PLL_AVDD", "LED_5V"]
for i, net in enumerate(rails):
    sh.flag(net, snap(330 + i * 10.16), snap(320.04))
notes = [
    "NOTES",
    "1. Powered by the phone (USB-C sink through U14, Q1, Q2), or by a charger on J4 through D2.",
    "   About 1 W typical, well inside the 4.5 W an iPhone supplies.",
    "2. XU316 runs XMOS USB Audio 2.0 firmware: asynchronous, up to 32-bit / 384 kHz.",
    "   Volume is controlled from the phone.",
    "3. MCLK_SEL: 0 = 24.576 MHz (48 kHz family), 1 = 22.5792 MHz (44.1 kHz family).",
    "   The idle oscillator's output is off (high impedance); R22 / R23 hold its line low.",
    "4. Power-up order 5 V -> 1.8 V -> 0.9 V core (U3 enabled by +1V8_D):",
    "   the XU316's VDDIOB18 must not come up last.",
    "5. CS43131 outputs are ground-centred (internal charge pump): no output capacitors.",
    "6. DAC support values follow the Cirrus typical-connection figure and two working",
    "   XU316 + CS43131 designs; verify against Cirrus DS1155 before ordering.",
    "7. J2 (CTIA): tip = left (HPOUTA), ring 1 = right (HPOUTB), ring 2 = GND, sleeve = mic.",
    "8. J3 follows the XMOS XTAG 4 xSYS2 pinout: pin 1 VREF, even pins JTAG/xLINK.",
    "9. SW1-SW5 (IP67 C&K KSC7) are USB HID media keys, read on XMOS port 8D (bits 3-7; bits 0-2 masked).",
    "10. I2C (1.8 V, 4.7k pull-ups): CS43131 0x30, TCA6408A 0x20, TPS25751 0x22, IS31FL3737B 0x50, TLV320ADC3120 0x4C-0x4F.",
    "11. U14 boots in AlwaysEnableSink; the XMOS loads its configuration image (TI web tool) over I2C.",
    "    With a charger on J4 the XMOS asks for a PR_Swap: the phone is charged and stays USB host.",
    "12. J2 tip switch: closed (to tip) without a plug, open with a plug. R41 pulls HP_DETECT high.",
    "13. Spectrum display: band b = CS(10-b) on the anodes, level l = SW(8-l) on the cathodes.",
    "    Levels 0-4 green, 5-6 yellow, 7 red; LED current from +5V through R42/C76.",
    "14. Headset mic: U17 shares DAC_SCLK / DAC_LRCK as an I2S target (PCM modes only), SDOUT to XU316 X1D34.",
    "    Channel 2 reads the mic line's DC level: inline remote buttons and 3-pole plugs.",
    "15. Rev 3.0 sealing: J1/J4 IPX8 Amphenol receptacles, SW1-SW5 IP67; the jack is sealed by the case.",
]
for i, t in enumerate(notes):
    sh.text(t, 20, 327 + i * 3.6, size=1.6 if i else 2.4)

for b in sh.check()[:40]:
    print("TOUCH", b)
sh.write(os.path.join(OUT, PROJECT + ".kicad_sch"), TITLE, REV, DATE, paper="A1",
         comments=["XMOS XU316 + Cirrus CS43131, bus powered, one 3.5 mm output",
                   "Board: 64 x 95 mm, MagSafe Wallet size, 4 layers, 12 x 38 mm plug notch"])

# project symbol library + table
symlib = S("kicad_symbol_lib", S("version", 20220914), S("generator", Sym("kicad_symbol_editor")), XU, CS, MUX, PD, EXP, LEDDRV, ADC)
open(os.path.join(OUT, PROJECT + ".kicad_sym"), "w").write(dump(symlib) + "\n")
open(os.path.join(OUT, "sym-lib-table"), "w").write(
    '(sym_lib_table\n  (version 7)\n  (lib (name "%s")(type "KiCad")(uri "${KIPRJMOD}/%s.kicad_sym")(options "")(descr "Project symbols"))\n)\n' % (PROJECT, PROJECT))
print("schematic items:", len(sh.items))
