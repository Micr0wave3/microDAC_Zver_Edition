"""Hi-fi revision: XMOS XU316 (QF60A, 1.8 V I/O) + Cirrus CS43131, bus powered.
Single source of truth: parts, footprints and pin->net maps."""

PROJECT = "magsafe_hifi_dac"
TITLE = "MagSafe Hi-Fi USB-C DAC"
REV = "3.2"
DATE = "2026-11-26"
GND = "GND"
PRJ_LIB = PROJECT

def two(a, b):
    return {"1": a, "2": b}

R0402 = "Resistor_SMD:R_0402_1005Metric"
C0402 = "Capacitor_SMD:C_0402_1005Metric"
R0603 = "Resistor_SMD:R_0603_1608Metric"
C0603 = "Capacitor_SMD:C_0603_1608Metric"
C0805 = "Capacitor_SMD:C_0805_2012Metric"
L0603 = "Inductor_SMD:L_0603_1608Metric"
L0402 = "Inductor_SMD:L_0402_1005Metric"

PARTS = []
def P(ref, lib, value, fp, nets, mpn="", desc="", block=""):
    PARTS.append(dict(ref=ref, lib=lib, value=value, fp=fp, nets=nets, mpn=mpn, desc=desc, block=block))

def R(ref, value, a, b, desc="", fp=R0603, block=""):     # rev 3.1: nothing below 0603 (hand placing)
    P(ref, "Device:R", value, fp, two(a, b), desc=desc, block=block)

def C(ref, value, a, b=GND, desc="", fp=C0603, block=""):
    P(ref, "Device:C", value, fp, two(a, b), desc=desc, block=block)

def FB(ref, a, b, value="600R@100MHz", mpn="Murata BLM18KG601SN1D", fp=L0603, desc="Ferrite bead", block=""):
    P(ref, "Device:FerriteBead_Small", value, fp, two(a, b), mpn=mpn, desc=desc, block=block)

# =============================================================== USB-C input
B = "usb"
P("J1", "Connector:USB_C_Receptacle_USB2.0_16P", "USB_C_Receptacle",
  PRJ_LIB + ":USB_C_Receptacle_Amphenol_124019772112A",
  {"A1": GND, "A12": GND, "B1": GND, "B12": GND, "S1": GND,
   "A4": "VBUS_PHONE", "A9": "VBUS_PHONE", "B4": "VBUS_PHONE", "B9": "VBUS_PHONE",
   "A5": "CC1", "B5": "CC2", "A6": "USB_DP", "B6": "USB_DP", "A7": "USB_DM", "B7": "USB_DM",
   "A8": None, "B8": None},
  mpn="Amphenol 124019772112A",
  desc="USB-C receptacle to the phone, USB 2.0 high speed (CC on U14); IPX8 sealed, O-ring nose seals in the case wall", block=B)
P("U1", "Power_Protection:USBLC6-2SC6", "USBLC6-2SC6", "Package_TO_SOT_SMD:SOT-23-6",
  {"1": "USB_DP", "6": "USB_DP", "3": "USB_DM", "4": "USB_DM", "2": GND, "5": "VBUS_PHONE"},
  mpn="ST USBLC6-2SC6", desc="USB 2.0 HS ESD protection", block=B)
FB("FB1", "VSYS", "+5V", desc="System 5 V input filter, 1.3 A", block=B)
C("C1", "10uF", "+5V", GND, "VBUS bulk, X5R 16 V", fp=C0805, block=B)

# =============================================================== Charge-through (rev 2.4)
# J4 takes a USB-C charger (5 V, plain Rd sink). U14 (TI TPS25751S) runs the phone port J1:
# without a charger it is a sink (phone powers the board through Q1/Q2); with a charger it
# power-role-swaps to source and feeds the phone 5 V from J4 through its internal 3 A switch,
# while the phone stays USB host. D2 powers the board straight from the charger. U14 needs a
# configuration image loaded over I2C by the XMOS at boot; until then it boots in
# AlwaysEnableSink (ADCIN1 = 2, ADCIN2 = 0: I2C address 0x22) and the board works as before.
B = "chg"
P("J4", "Connector:USB_C_Receptacle_USB2.0_16P", "USB_C_Receptacle",
  PRJ_LIB + ":USB_C_Receptacle_Amphenol_124019772112A",
  {"A1": GND, "A12": GND, "B1": GND, "B12": GND, "S1": GND,
   "A4": "VBUS_CHG", "A9": "VBUS_CHG", "B4": "VBUS_CHG", "B9": "VBUS_CHG",
   "A5": "CHG_CC1", "B5": "CHG_CC2", "A6": None, "B6": None, "A7": None, "B7": None,
   "A8": None, "B8": None},
  mpn="Amphenol 124019772112A", desc="USB-C charger input, power only; IPX8 sealed like J1", block=B)
R("R1", "5.1k", "CHG_CC1", GND, "Charger port CC1 Rd (5 V sink)", block=B)
R("R2", "5.1k", "CHG_CC2", GND, "Charger port CC2 Rd (5 V sink)", block=B)
U14 = {"1": "PD_LDO3V3", "2": "PD_ADCIN1", "3": GND, "4": "PD_LDO1V5", "5": GND, "6": "CHG_DET",
       "7": GND, "8": "I2C_SDA", "9": "I2C_SCL", "10": GND, "11": GND, "12": GND, "13": GND,
       "14": GND, "15": GND, "16": GND, "17": "PD_I2CC_IRQ", "18": GND, "19": "VSYS",
       "20": "PD_GATE_VSYS", "21": "PD_GATE_VBUS", "22": GND, "23": GND, "24": "CC1", "25": "CC2",
       "26": "VBUS_PHONE", "27": "VBUS_PHONE", "28": "VBUS_CHG", "29": "VBUS_CHG", "30": GND,
       "31": GND, "32": "+3V3_USB", "33": GND}
P("U14", PRJ_LIB + ":TPS25751S", "TPS25751S",
  "Package_DFN_QFN:Texas_RSN_WQFN-32-1EP_4x4mm_P0.4mm_EP2.8x2.8mm", U14,
  mpn="TI TPS25751SRSMR", desc="USB-C PD controller, phone port: sink, or 5 V source while charging", block=B)
P("Q1", "Transistor_FET:AO3400A", "AO3400A", "Package_TO_SOT_SMD:SOT-23",
  {"1": "PD_GATE_VBUS", "2": "VBUS_PHONE", "3": "SINK_MID"},
  mpn="AOS AO3400A", desc="Sink path, VBUS side (back-to-back with Q2)", block=B)
P("Q2", "Transistor_FET:AO3400A", "AO3400A", "Package_TO_SOT_SMD:SOT-23",
  {"1": "PD_GATE_VSYS", "2": "VSYS", "3": "SINK_MID"},
  mpn="AOS AO3400A", desc="Sink path, system side", block=B)
P("D1", "Device:D_Schottky", "B5819W", "Diode_SMD:D_SOD-123", {"1": "VBUS_PHONE", "2": GND},
  mpn="B5819W", desc="VBUS to GND clamp for cable unplug transients (TI recommendation)", block=B)
P("D2", "Device:D_Schottky", "B5819W", "Diode_SMD:D_SOD-123", {"1": "VSYS", "2": "VBUS_CHG"},
  mpn="B5819W", desc="Charger powers the board; blocks the phone's 5 V from the charger port", block=B)
P("D3", "Device:D_Zener", "SMF5.0A", "Diode_SMD:D_SOD-123F", {"1": "VBUS_PHONE", "2": GND},
  mpn="Littelfuse SMF5.0A", desc="Phone port VBUS surge/ESD", block=B)
P("D4", "Device:D_Zener", "SMF5.0A", "Diode_SMD:D_SOD-123F", {"1": "VBUS_CHG", "2": GND},
  mpn="Littelfuse SMF5.0A", desc="Charger port VBUS surge/ESD", block=B)
R("R32", "82k", "PD_LDO3V3", "PD_ADCIN1", "ADCIN1 divider top: decodes to 2 (I2C 0x22, AlwaysEnableSink)", block=B)
R("R33", "10k", "PD_ADCIN1", GND, "ADCIN1 divider bottom", block=B)
R("R34", "10k", "PD_I2CC_IRQ", "PD_LDO3V3", "Unused I2Cc IRQ pull-up (TI: do not ground)", block=B)
R("R35", "10k", "VBUS_CHG", "CHG_DET", "Charger present divider: 5 V -> 3.0 V", block=B)
R("R36", "15k", "CHG_DET", GND, "Charger present divider bottom", block=B)
C("C62", "4.7uF", "VBUS_PHONE", GND, "U14 VBUS decoupling, X5R 10 V", fp=C0603, block=B)
C("C63", "330pF", "CC1", GND, "CC1 capacitor (TI: 330 pF, no via before the pin)", block=B)
C("C64", "330pF", "CC2", GND, "CC2 capacitor", block=B)
C("C65", "10uF", "PD_LDO3V3", GND, "U14 LDO_3V3", fp=C0603, block=B)
C("C66", "10uF", "PD_LDO1V5", GND, "U14 LDO_1V5", fp=C0603, block=B)
C("C67", "10uF", "+3V3_USB", GND, "U14 VIN_3V3", fp=C0603, block=B)
C("C68", "22uF", "VSYS", GND, "Sink path output (TI: 22 + 22 + 10 uF; C1 after FB1 is the 10 uF)", fp=C0805, block=B)
C("C69", "22uF", "VSYS", GND, "Sink path output", fp=C0805, block=B)
C("C71", "10uF", "VBUS_CHG", GND, "PP5V decoupling at U14, X5R 10 V", fp=C0603, block=B)
C("C72", "100uF", "VBUS_CHG", GND, "PP5V bulk (TI: 2 x 100 uF), X5R 6.3 V", fp="Capacitor_SMD:C_1206_3216Metric", block=B)
C("C73", "100uF", "VBUS_CHG", GND, "PP5V bulk", fp="Capacitor_SMD:C_1206_3216Metric", block=B)

# =============================================================== Status LED (rev 2.4)
# TCA6408A I/O expander on the shared 1.8 V I2C bus (address 0x20) sinks the cathodes of
# three status LEDs (red, green, blue) lit from +3V3_USB, so the LEDs need no XMOS pin.
B = "led"
P("U15", PRJ_LIB + ":TCA6408A", "TCA6408APWR", "Package_SO:TSSOP-16_4.4x5mm_P0.65mm",
  {"1": "+1V8_D", "2": GND, "3": "EXP_RST_N", "4": "LED_R", "5": "LED_G", "6": "LED_B", "7": None,
   "8": GND, "9": None, "10": None, "11": None, "12": None, "13": None, "14": "I2C_SCL",
   "15": "I2C_SDA", "16": "+3V3_USB"},
  mpn="TI TCA6408APWR", desc="I2C I/O expander, 1.8 V bus side, 3.3 V port side", block=B)
R("R37", "10k", "EXP_RST_N", "+1V8_D", "Expander RESET pull-up", block=B)
C("C74", "100nF", "+1V8_D", GND, "Expander VCCI", block=B)
C("C75", "100nF", "+3V3_USB", GND, "Expander VCCP", block=B)
# rev 3.2: three 0603 LEDs in place of the Cree RGB part (out of stock at LCSC). Each LED's cathode goes
# straight to its expander pin and its resistor sits on the anode side, to +3V3_USB (same current as before).
P("D7", "Device:LED", "LTST-C191KRKT", "LED_SMD:LED_0603_1608Metric", {"1": "LED_R", "2": "LED_RA"},
  mpn="Lite-On LTST-C191KRKT", desc="Status LED, red 631 nm, 0603", block=B)
P("D89", "Device:LED", "LTST-C191KGKT", "LED_SMD:LED_0603_1608Metric", {"1": "LED_G", "2": "LED_GA"},
  mpn="Lite-On LTST-C191KGKT", desc="Status LED, yellow-green 571 nm, 0603", block=B)
P("D90", "Device:LED", "XL-1608UBC-04", "LED_SMD:LED_0603_1608Metric", {"1": "LED_B", "2": "LED_BA"},
  mpn="XINGLIGHT XL-1608UBC-04", desc="Status LED, blue 470 nm, 0603", block=B)
R("R38", "1.5k", "LED_RA", "+3V3_USB", "Red, about 1 mA", block=B)
R("R39", "1.5k", "LED_GA", "+3V3_USB", "Green, about 1 mA", block=B)
R("R40", "470", "LED_BA", "+3V3_USB", "Blue, about 1 mA", block=B)

# =============================================================== Spectrum display (rev 2.5)
# 10 bands x 8 levels of 0603 LEDs (rev 3.1; 0402 up to 3.0) in the right column under the keys, driven by an IS31FL3737B
# 12 x 12 matrix driver on the shared 1.8 V I2C bus (address 0x50: ADDR = GND, VIO = 1.8 V). Rev 3.2: the
# IS31FL3737B (QFN-40 5x5, at LCSC) replaces the IS31FL3733B (QFN-48 6x6, not at LCSC); its pins sit in
# the same order, so the display wiring is unchanged.
# Band b (0 = 31 Hz at the top ... 9 = 16 kHz at the bottom) is anode line CS(10 - b); level l
# (0 = quietest, next to the keys' traces ... 7 = loudest, at the board edge) is cathode line SW(8 - l).
# Levels 0-4 green, 5-6 yellow, 7 red. The LED current comes from +5V through R42 + C76, so its
# scan pulses stay local; the 26.7 kHz PWM setting of the B version keeps them above the audio band.
B = "spec"
u16 = {str(n): None for n in range(1, 42)}
for k, pin in enumerate([1, 2, 3, 5, 6, 7, 8, 9], 1):          # SW1-SW8 (SW9-SW12 on 10, 12-14 unused)
    u16[str(pin)] = "SPEC_SW%d" % k
for k, pin in enumerate([15, 16, 17, 18, 20, 21, 22, 23, 24, 25], 1):  # CS1-CS10 (CS11, CS12 on 27, 28 unused)
    u16[str(pin)] = "SPEC_CS%d" % k
u16.update({"4": GND, "11": GND, "19": "LED_5V", "26": "LED_5V", "29": GND, "30": "SPEC_RSET",
            "31": "LED_5V", "32": "+1V8_D", "34": "I2C_SDA", "35": "I2C_SCL", "36": GND,
            "38": "SPEC_SDB", "39": GND, "40": GND, "41": GND})
P("U16", PRJ_LIB + ":IS31FL3737B", "IS31FL3737B-QFLS4-TR", "Package_DFN_QFN:QFN-40-1EP_5x5mm_P0.4mm_EP3.6x3.6mm_ThermalVias",
  u16, mpn="Lumissil IS31FL3737B-QFLS4-TR", desc="12 x 12 matrix LED driver, I2C, 8-bit PWM per LED, QFN-40 5x5", block=B)
R("R42", "2.2", "+5V", "LED_5V", "LED supply filter (with C76: about 3 kHz)", fp=R0603, block=B)
C("C76", "22uF", "LED_5V", GND, "LED supply bulk, takes the scan pulses, X5R 6.3 V", fp=C0603, block=B)
C("C77", "1uF", "LED_5V", GND, "LED driver PVCC", block=B)
C("C78", "100nF", "LED_5V", GND, "LED driver VCC", block=B)
C("C79", "1uF", "+1V8_D", GND, "LED driver VIO (datasheet: 0.47 uF)", block=B)
R("R43", "33k", "SPEC_RSET", GND, "LED peak current 25 mA at full global current", block=B)
R("R44", "100k", "SPEC_SDB", "+1V8_D", "LED driver enable (software shutdown is used)", block=B)
SPEC_COLOURS = ["green"] * 5 + ["yellow"] * 2 + ["red"]
SPEC_LED = {"green": ("LTST-C191KGKT", "Lite-On LTST-C191KGKT", "yellow-green 571 nm"),    # rev 3.1: 0603
            "yellow": ("LTST-C191KSKT", "Lite-On LTST-C191KSKT", "yellow 591 nm"),
            "red": ("LTST-C191KRKT", "Lite-On LTST-C191KRKT", "red 631 nm")}
for b in range(10):
    for l in range(8):
        val, mpn, what = SPEC_LED[SPEC_COLOURS[l]]
        P("D%d" % (8 + b * 8 + l), "Device:LED", val, "LED_SMD:LED_0603_1608Metric",
          {"1": "SPEC_SW%d" % (8 - l), "2": "SPEC_CS%d" % (10 - b)}, mpn=mpn,
          desc="Spectrum LED, band %d, level %d, %s" % (b, l, what), block=B)

# =============================================================== Power
B = "pwr"
# 1.8 V digital buck
P("U2", "Regulator_Switching:TLV62569DBV", "TLV62569DBV", "Package_TO_SOT_SMD:SOT-23-5",
  {"1": "+5V", "2": GND, "3": "SW_1V8", "4": "+5V", "5": "FB_1V8"},
  mpn="TI TLV62569DBVR", desc="Buck 5 V -> 1.8 V digital (XMOS I/O, flash, DAC logic)", block=B)
P("L1", "Device:L", "2.2uH", "Inductor_SMD:L_1008_2520Metric", two("SW_1V8", "+1V8_D"),
  mpn="Murata DFE252012PD-2R2M=P2", desc="Buck inductor, >=1.5 A", block=B)
R("R3", "200k", "+1V8_D", "FB_1V8", "1.8 V divider top (0.6 V ref)", block=B)
R("R4", "100k", "FB_1V8", GND, "1.8 V divider bottom", block=B)
C("C2", "10uF", "+5V", GND, "Buck input, X5R 10 V", fp=C0603, block=B)
C("C3", "22uF", "+1V8_D", GND, "Buck output, X5R 6.3 V", fp=C0805, block=B)
# 0.9 V core buck, enabled by 1.8 V (XU316: VDDIOB18 must not come up last)
P("U3", "Regulator_Switching:TLV62569DBV", "TLV62569DBV", "Package_TO_SOT_SMD:SOT-23-5",
  {"1": "+1V8_D", "2": GND, "3": "SW_0V9", "4": "+5V", "5": "FB_0V9"},
  mpn="TI TLV62569DBVR", desc="Buck 5 V -> 0.9 V XU316 core, sequenced after 1.8 V", block=B)
P("L2", "Device:L", "2.2uH", "Inductor_SMD:L_1008_2520Metric", two("SW_0V9", "+0V9"),
  mpn="Murata DFE252012PD-2R2M=P2", desc="Buck inductor, >=1.5 A", block=B)
R("R5", "100k", "+0V9", "FB_0V9", "0.9 V divider top", block=B)
R("R6", "200k", "FB_0V9", GND, "0.9 V divider bottom", block=B)
C("C4", "10uF", "+5V", GND, "Buck input, X5R 10 V", fp=C0603, block=B)
C("C5", "22uF", "+0V9", GND, "Buck output, X5R 6.3 V", fp=C0805, block=B)
# 3.3 V for the USB PHY only
P("U4", "Regulator_Linear:TLV75533PDBV", "TLV75533PDBV", "Package_TO_SOT_SMD:SOT-23-5",
  {"1": "+5V", "2": GND, "3": "+5V", "4": None, "5": "+3V3_USB"},
  mpn="TI TLV75533PDBVR", desc="LDO 3.3 V for XU316 USB_VDD33", block=B)
C("C6", "1uF", "+5V", GND, "LDO input", block=B)
C("C7", "1uF", "+3V3_USB", GND, "LDO output", block=B)
# 1.8 V for the DAC's Class-H charge pump (VCP)
P("U5", "Regulator_Linear:AP2112K-1.8", "AP2112K-1.8", "Package_TO_SOT_SMD:SOT-23-5",
  {"1": "+5V", "2": GND, "3": "+5V", "4": None, "5": "+1V8_VCP"},
  mpn="Diodes AP2112K-1.8TRG1", desc="LDO 1.8 V for CS43131 VCP", block=B)
C("C8", "1uF", "+5V", GND, "LDO input", block=B)
C("C9", "1uF", "+1V8_VCP", GND, "LDO output", block=B)

def lownoise_ldo(ref, sym, value, mpn, out, cin, cout, desc):
    # TPS7A20: 7 uVrms, 95 dB PSRR at 1 kHz, no noise-bypass capacitor; EN tied to IN
    P(ref, "Regulator_Linear:" + sym, value, "Package_TO_SOT_SMD:SOT-23-5",
      {"1": "+5V", "2": GND, "3": "+5V", "4": None, "5": out},
      mpn=mpn, desc=desc, block="ana")
    C(cin, "4.7uF", "+5V", GND, "LDO input", fp=C0603, block="ana")
    C(cout, "10uF", out, GND, "LDO output, low ESR (<100 mOhm)", fp=C0805, block="ana")

lownoise_ldo("U6", "TLV75518PDBV", "TPS7A2018PDBV", "TI TPS7A2018PDBVR", "+1V8_A", "C11", "C12",
             "Low-noise 1.8 V: CS43131 VA")
lownoise_ldo("U7", "TLV75533PDBV", "TPS7A2033PDBV", "TI TPS7A2033PDBVR", "+3V3_VP", "C14", "C15",
             "Low-noise 3.3 V: CS43131 VP (headphone amp)")
lownoise_ldo("U8", "TLV75518PDBV", "TPS7A2018PDBV", "TI TPS7A2018PDBVR", "+1V8_CLK", "C17", "C18",
             "Low-noise 1.8 V: audio oscillators")

# =============================================================== XMOS
B = "xmos"
U9 = {
    # tile power
    "4": "+0V9", "12": "+0V9", "19": "+0V9", "27": "+0V9", "34": "+0V9", "42": "+0V9", "49": "+0V9",
    "57": "+0V9", "61": "+0V9", "62": "+0V9", "63": "+0V9", "64": "+0V9", "65": GND,
    "8": "+1V8_D", "38": "+1V8_D", "52": "+1V8_D", "17": "+1V8_D", "26": "+1V8_D",
    "22": "PLL_AVDD", "30": "+3V3_USB", "31": "+1V8_D",
    # clocks / system
    "15": "XOUT", "16": "XIN", "21": "RST_N", "18": "TDI", "20": "TDO", "23": "TMS", "24": "TCK", "25": None,
    # USB
    "28": "USB_DM", "29": "USB_DP",
    # QSPI boot flash (tile 0)
    "3": "QSPI_CS", "5": "QSPI_CLK", "59": "QSPI_IO0", "1": "QSPI_IO1", "60": "QSPI_IO2", "2": "QSPI_IO3",
    # MCLK into both tiles
    "7": "MCLK_X", "14": "MCLK_X",
    # I2S to DAC (tile 1)
    "9": "I2S_DATA_X", "10": "I2S_LRCK_X", "13": "I2S_BCLK_X",
    # control
    "39": "MCLK_SEL", "32": "DAC_RST_N", "44": "I2C_SCL", "45": "I2C_SDA",
    # xSCOPE link (XL0) to debug header
    "33": "XL_DN1", "35": "XL_DN0", "36": "XL_UP0_X", "37": "XL_UP1_X",
    # unused GPIO
    "6": None, "11": None, "40": None, "41": None, "43": None, "46": "BTN_VOLUP", "47": "BTN_PLAY", "48": "BTN_NEXT",
    "50": "BTN_VOLDN", "51": "BTN_PREV", "53": "ADC_DOUT", "54": None, "55": None, "56": None, "58": None,
}
P("U9", PRJ_LIB + ":XU316-1024-QF60A", "XU316-1024-QF60A-C24", PRJ_LIB + ":XMOS_QFN-60_7x7mm_P0.4mm_5EP", U9,
  mpn="XMOS XU316-1024-QF60A-C24", desc="xcore.ai USB 2.0 HS audio processor, 1.8 V I/O", block=B)
P("Y1", "Device:Crystal_GND24", "24MHz", "Crystal:Crystal_SMD_3225-4Pin_3.2x2.5mm",
  {"1": "XTAL_D", "2": GND, "3": "XIN", "4": GND},
  mpn="YXC X322524MOB4SI", desc="24 MHz, 12 pF load, 10 ppm", block=B)
R("R10", "680", "XOUT", "XTAL_D", "Crystal drive limit (XMOS Rd)", block=B)
R("R11", "1M", "XIN", "XOUT", "Crystal feedback (XMOS Rf)", block=B)
C("C19", "22pF", "XTAL_D", GND, "Crystal load, C0G", block=B)
C("C20", "22pF", "XIN", GND, "Crystal load, C0G", block=B)
FB("FB2", "+0V9", "PLL_AVDD", value="600R@100MHz", mpn="Murata BLM18KG601SN1D", fp=L0603,
   desc="PLL_AVDD filter (XMOS recommended)", block=B)
C("C21", "1uF", "PLL_AVDD", GND, "PLL_AVDD filter", block=B)
for i in range(8):
    C("C%d" % (22 + i), "100nF", "+0V9", GND, "XU316 VDD decoupling", block=B)
C("C30", "10uF", "+0V9", GND, "XU316 VDD bulk", fp=C0603, block=B)
for i in range(5):
    C("C%d" % (31 + i), "100nF", "+1V8_D", GND, "XU316 VDDIO / VDDIOB18 decoupling", block=B)
C("C36", "1uF", "+1V8_D", GND, "XU316 USB_VDD18", block=B)
C("C37", "100nF", "+3V3_USB", GND, "XU316 USB_VDD33", block=B)
C("C38", "10uF", "+1V8_D", GND, "1.8 V bulk at XU316", fp=C0603, block=B)
R("R12", "10k", "RST_N", "+1V8_D", "Reset pull-up", block=B)
C("C39", "100nF", "RST_N", GND, "Reset delay", block=B)
# boot flash (1.8 V part!)
P("U10", "Memory_Flash:W25Q32JVSS", "W25Q32JWSSIQ", "magsafe_hifi_dac:SOIC-8_5.23x5.23mm_P1.27mm",
  {"1": "QSPI_CS", "2": "QSPI_IO1", "3": "QSPI_IO2", "4": GND, "5": "QSPI_IO0", "6": "QSPI_CLK",
   "7": "QSPI_IO3", "8": "+1V8_D"},
  mpn="Winbond W25Q32JWSSIQ (1.8 V)", desc="32 Mbit QSPI boot flash, 1.8 V version", block=B)
R("R13", "10k", "QSPI_CS", "+1V8_D", "Flash CS pull-up", block=B)
C("C40", "100nF", "+1V8_D", GND, "Flash decoupling", block=B)
# xTAG / xSYS2 debug header
P("J3", "Connector_Generic:Conn_02x10_Odd_Even", "xSYS2 (XTAG)", "Connector_PinHeader_1.27mm:PinHeader_2x10_P1.27mm_Vertical_SMD",
  # XMOS XTAG 4 xSYS2 pinout (XTAG4 datasheet): odd pins are references/GND, even pins signals
  {"1": "+1V8_D", "2": "TMS", "3": GND, "4": "TCK", "5": GND, "6": "TDO", "7": GND, "8": "TDI",
   "9": GND, "10": "RST_N", "11": "+1V8_D", "12": "XL_DN1", "13": GND, "14": "XL_DN0",
   "15": GND, "16": "XL_UP0", "17": GND, "18": "XL_UP1", "19": GND, "20": None},
  mpn="2x10 1.27 mm SMD header", desc="XMOS XTAG4 programming / xSCOPE", block=B)
R("R14", "33", "XL_UP0_X", "XL_UP0", "xSCOPE link series", block=B)
R("R15", "33", "XL_UP1_X", "XL_UP1", "xSCOPE link series", block=B)
R("R16", "4.7k", "I2C_SCL", "+1V8_D", "I2C pull-up", block=B)
R("R17", "4.7k", "I2C_SDA", "+1V8_D", "I2C pull-up", block=B)
R("R18", "33", "I2S_DATA_X", "DAC_SDIN", "I2S series termination", block=B)
R("R19", "33", "I2S_LRCK_X", "DAC_LRCK", "I2S series termination", block=B)
R("R20", "33", "I2S_BCLK_X", "DAC_SCLK", "I2S series termination", block=B)
R("R21", "100k", "DAC_RST_N", GND, "Holds DAC in reset until XMOS boots", block=B)

# =============================================================== Media buttons (USB HID consumer control)
B = "btn"
# Rev 3.0: IP67 sealed C&K KSC7 switches under TPU caps in the case lid.
# Tactile switches to GND, 10k pull-ups to the 1.8 V I/O rail. XU316 tile-0 inputs:
# port 8D (read as one 8-bit input, bits 0-2 belong to 1M/1N/1O and are masked off; the narrower
# I2C ports keep priority on X0D37/X0D38). Rev 3.0 (keys moved to the top-left cross, lanes re-ordered):
# bit 3 X0D39 play/pause, bit 4 X0D40 vol+, bit 5 X0D41 vol-, bit 6 X0D42 next, bit 7 X0D43 prev
for i, (net, what) in enumerate([("BTN_VOLUP", "Volume up"), ("BTN_VOLDN", "Volume down"),
                                 ("BTN_PLAY", "Play / pause"), ("BTN_PREV", "Previous track"),
                                 ("BTN_NEXT", "Next track")]):
    P("SW%d" % (i + 1), "Switch:SW_Push", "SW_Push", "Button_Switch_SMD:SW_Push_1P1T_NO_CK_KSC7xxJ", two(net, GND),
      mpn="C&K KSC741J LFS", desc=what + " button, IP67 sealed tact switch 6.2 x 6.2 mm, 4.3 mm actuator, 390 gf", block=B)
    R("R%d" % (27 + i), "10k", net, "+1V8_D", what + " button pull-up", block=B)

# =============================================================== Audio clocks
B = "clk"
# rev 3.2: SCTF SX2M (LCSC) in place of the Kyocera parts: same 2.5 x 2.0 mm pads and pins, 1.62-3.63 V,
# pin 1 is output enable (tri-state), so the idle oscillator keeps running with its output off
P("X1", "Oscillator:SG-210STF", "24.576MHz", "Oscillator:Oscillator_SMD_SeikoEpson_SG210-4Pin_2.5x2.0mm",
  {"1": "EN_48", "2": GND, "3": "OSC_48", "4": "+1V8_CLK"},
  mpn="SCTF SX2M24.576M20F30TNN", desc="Audio oscillator 24.576 MHz, 48 kHz family, output enable", block=B)
P("X2", "Oscillator:SG-210STF", "22.5792MHz", "Oscillator:Oscillator_SMD_SeikoEpson_SG210-4Pin_2.5x2.0mm",
  {"1": "MCLK_SEL", "2": GND, "3": "OSC_44", "4": "+1V8_CLK"},
  mpn="SCTF SX2M22.5792M20F30TNN", desc="Audio oscillator 22.5792 MHz, 44.1 kHz family, output enable", block=B)
P("U11", "74xGxx:74LVC1G04", "74LVC1G04", "Package_TO_SOT_SMD:SOT-23-5",
  {"1": None, "2": "MCLK_SEL", "3": GND, "4": "EN_48", "5": "+1V8_CLK"},
  mpn="TI SN74LVC1G04DBVR", desc="Only one oscillator output is on at a time", block=B)
P("U12", PRJ_LIB + ":74LVC1G157", "74LVC1G157", "Package_TO_SOT_SMD:SOT-23-6",
  {"1": "OSC_44", "2": GND, "3": "OSC_48", "4": "MCLK", "5": "+1V8_CLK", "6": "MCLK_SEL"},
  mpn="Nexperia 74LVC1G157GV,125", desc="MCLK select: S=0 24.576 MHz, S=1 22.5792 MHz", block=B)
R("R22", "100k", "OSC_48", GND, "Defined level when the oscillator output is off", block=B)
R("R26", "100k", "MCLK_SEL", GND, "Defines the clock select (48 kHz family) before the XMOS drives it", block=B)
R("R23", "100k", "OSC_44", GND, "Defined level when the oscillator output is off", block=B)
R("R24", "22", "MCLK", "DAC_MCLK", "MCLK series termination to DAC", block=B)
R("R25", "33", "MCLK", "MCLK_X", "MCLK series termination to XU316", block=B)
C("C41", "100nF", "+1V8_CLK", GND, "Oscillator decoupling", block=B)
C("C42", "100nF", "+1V8_CLK", GND, "Oscillator decoupling", block=B)
C("C43", "100nF", "+1V8_CLK", GND, "Logic decoupling", block=B)
C("C44", "100nF", "+1V8_CLK", GND, "Mux decoupling", block=B)

# =============================================================== DAC + headphone amp
B = "dac"
FB("FB3", "+1V8_D", "+1V8_DAC", desc="Isolates DAC logic supply", block=B)
U13 = {
    "1": "I2C_SCL", "2": "DAC_SDIN", "3": None, "4": "+1V8_DAC", "5": "FILT_P", "6": "FILT_N",
    "7": "+1V8_A", "8": GND, "9": "NEG_VA", "10": "FLYP_VA", "11": "FLYN_VA",
    "12": GND, "13": GND, "14": "HP_L", "15": GND, "16": "HP_R", "17": GND,
    "18": "VCP_FILT_N", "19": GND, "20": "FLYN_VCP", "21": "VCP_FILT_P", "22": "HP_DET",
    "23": "FLYC_VCP", "24": "FLYP_VCP", "25": "+1V8_VCP", "26": "+3V3_VP", "27": None,
    "28": "DAC_RST_N", "29": None, "30": GND, "31": "+1V8_DAC", "32": None, "33": None,
    "34": "DAC_SCLK", "35": GND, "36": None, "37": "DAC_MCLK", "38": "DAC_LRCK", "39": "I2C_SDA",
    "40": None, "41": GND,
}
P("U13", PRJ_LIB + ":CS43131", "CS43131-CNZ", "Package_DFN_QFN:QFN-40-1EP_5x5mm_P0.4mm_EP3.6x3.6mm_ThermalVias", U13,
  mpn="Cirrus Logic CS43131-CNZ", desc="130 dB DAC with ground-centred headphone amp", block=B)
# rev 3.2: 10 uF + 4.7 uF 0603 X5R in parallel for each 15 uF (no 15 uF in stock at LCSC)
C("C45", "10uF", "FILT_P", "+1V8_A", "FILT+ reference to VA (with C92: 14.7 uF), low ESR X5R", fp=C0603, block=B)
C("C92", "4.7uF", "FILT_P", "+1V8_A", "FILT+ reference to VA (with C45)", fp=C0603, block=B)
C("C46", "10uF", "FILT_N", "NEG_VA", "FILT- reference to -VA (with C93: 14.7 uF), low ESR X5R", fp=C0603, block=B)
C("C93", "4.7uF", "FILT_N", "NEG_VA", "FILT- reference to -VA (with C46)", fp=C0603, block=B)
C("C47", "2.2uF", "NEG_VA", GND, "-VA charge pump output", fp=C0603, block=B)
C("C48", "2.2uF", "FLYP_VA", "FLYN_VA", "-VA flying cap", fp=C0603, block=B)
C("C49", "2.2uF", "VCP_FILT_P", GND, "Class-H rail +", fp=C0603, block=B)
C("C50", "2.2uF", "VCP_FILT_N", GND, "Class-H rail -", fp=C0603, block=B)
C("C51", "2.2uF", "FLYP_VCP", "FLYC_VCP", "Class-H flying cap", fp=C0603, block=B)
C("C52", "2.2uF", "FLYC_VCP", "FLYN_VCP", "Class-H flying cap", fp=C0603, block=B)
C("C53", "2.2uF", "+1V8_A", GND, "VA decoupling", fp=C0603, block=B)
C("C54", "100nF", "+1V8_A", GND, "VA decoupling", block=B)
C("C55", "2.2uF", "+1V8_VCP", GND, "VCP decoupling", fp=C0603, block=B)
C("C56", "100nF", "+1V8_VCP", GND, "VCP decoupling", block=B)
C("C57", "4.7uF", "+3V3_VP", GND, "VP decoupling", fp=C0603, block=B)
C("C58", "100nF", "+3V3_VP", GND, "VP decoupling", block=B)
C("C59", "4.7uF", "+1V8_DAC", GND, "VD decoupling", fp=C0603, block=B)
C("C60", "100nF", "+1V8_DAC", GND, "VD decoupling", block=B)
C("C61", "100nF", "+1V8_DAC", GND, "VL decoupling", block=B)
# Rev 3.0: 4-pole (CTIA) jack: tip L, ring 1 R, ring 2 GND, sleeve mic. Splash sealing is done
# at the case: an O-ring on the jack's 5 mm nose seals it into the case wall bore.
P("J2", "Connector_Audio:AudioJack4_SwitchTR1", "3.5mm TRRS", "Connector_Audio:Jack_3.5mm_PJ31060-I_Horizontal",
  {"T": "HP_L", "TN": "HP_DET", "R1": "HP_R", "R1N": None, "R2": GND, "S": "HP_MIC"}, mpn="HOOYA PJ-31060",
  desc="3.5 mm 4-pole headset jack (CTIA) with tip switch (opens when a plug is in)", block=B)
R("R41", "47k", "HP_DET", "+3V3_VP", "Plug detect pull-up: high = plug in (HPDETECT_INV = 1)", block=B)
P("D5", "Device:D_TVS", "PESD5V0S1BA", "Diode_SMD:D_SOD-323", {"1": "HP_L", "2": GND},
  mpn="Nexperia PESD5V0S1BA,115", desc="Left output ESD, bidirectional (ground-centred output swings both ways)", block=B)
P("D6", "Device:D_TVS", "PESD5V0S1BA", "Diode_SMD:D_SOD-323", {"1": "HP_R", "2": GND},
  mpn="Nexperia PESD5V0S1BA,115", desc="Right output ESD, bidirectional", block=B)

# =============================================================== Headset mic (rev 3.0)
# TI TLV320ADC3120 stereo ADC, I2S target on the DAC's bit and frame clocks (its PLL runs from
# BCLK, no MCLK), on the shared I2C bus. Channel 2: the headset mic, AC coupled through C80,
# pseudo-differential against C81. Channel 1: the mic line's DC level through R46, DC coupled,
# single-ended against IN1M = GND (inline remote buttons short the mic through 0 / 240 / 470 ohm:
# play, vol+, vol-; about 0 V also means a 3-pole plug). SDOUT goes straight to XU316 X1D34
# (port 1K, tile 1). I2C address 0x4C-0x4F (the firmware scans for it).
B = "mic"
U17 = {"1": "ADC_IN1P", "2": GND, "3": "ADC_IN2P", "4": "ADC_IN2M", "5": GND, "6": "ADC_DOUT",
       "7": "DAC_SCLK", "8": "DAC_LRCK", "9": "+1V8_D", "10": GND, "11": None, "12": "I2C_SDA",
       "13": "I2C_SCL", "14": "ADC_DREG", "15": GND, "16": "+3V3_VP", "17": "ADC_AREG", "18": "ADC_VREF",
       "19": "MIC_BIAS", "20": GND, "21": GND}
P("U17", PRJ_LIB + ":TLV320ADC3120", "TLV320ADC3120", "Package_DFN_QFN:WQFN-20-1EP_3x3mm_P0.4mm_EP1.7x1.7mm",
  U17, mpn="TI TLV320ADC3120IRTER", desc="2-channel 106 dB audio ADC with mic bias, I2S/TDM, I2C", block=B)
R("R45", "2.2k", "MIC_BIAS", "HP_MIC", "Electret mic bias resistor (CTIA headsets)", block=B)
C("C80", "1uF", "HP_MIC", "ADC_IN2P", "Mic AC coupling, X7R", block=B)
C("C81", "1uF", "ADC_IN2M", GND, "IN2M AC ground (pseudo-differential mic input)", block=B)
R("R46", "22k", "HP_MIC", "ADC_IN1P", "Remote-button sense into the DC-coupled channel 1", block=B)
P("D88", "Device:D_TVS", "PESD5V0S1BA", "Diode_SMD:D_SOD-323", {"1": "HP_MIC", "2": GND},
  mpn="Nexperia PESD5V0S1BA,115", desc="Mic line ESD", block=B)
C("C83", "1uF", "+3V3_VP", GND, "U17 AVDD decoupling", block=B)
C("C85", "100nF", "+1V8_D", GND, "U17 IOVDD decoupling", block=B)
C("C86", "10uF", "ADC_AREG", GND, "U17 AREG (internal 1.8 V regulator), X5R 6.3 V", block=B)
C("C88", "10uF", "ADC_DREG", GND, "U17 DREG (digital core regulator), X5R 6.3 V", block=B)
C("C90", "1uF", "ADC_VREF", GND, "U17 VREF", block=B)
C("C91", "1uF", "MIC_BIAS", GND, "U17 MICBIAS", block=B)

# =============================================================== Mechanical
for i in range(1, 5):
    P("H%d" % i, "Mechanical:MountingHole", "M2", "MountingHole:MountingHole_2.2mm_M2", {}, block="mech")

BY_REF = {p["ref"]: p for p in PARTS}
assert len(BY_REF) == len(PARTS), "duplicate refs"

def netmap():
    m = {}
    for p in PARTS:
        for pin, n in p["nets"].items():
            if n:
                m.setdefault(n, []).append((p["ref"], pin))
    return m

if __name__ == "__main__":
    nm = netmap()
    print(len(PARTS), "parts", len(nm), "nets")
    for n, v in sorted(nm.items()):
        if len(v) < 2:
            print("SINGLE-PIN NET", n, v)
