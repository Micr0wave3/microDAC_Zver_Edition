"""Rev 3.2: where every part on the board comes from. One source for the JLCPCB BOM
(jlc_export.py) and the order lists (rev32_bom.py).

Every LCSC line here was in stock at LCSC when the part went on the board: the 25 November 2026
check of the rev 3.1 list (LCSC's own stock pages), and on 26 November 2026 again for the new
rev 3.2 parts and every line with fewer than 1,000 in stock. Only the user-sourced parts (the
XU316, the two sealed USB-C sockets and the five sealed keys) are not LCSC parts.

LINE: (refs, value, LCSC #, manufacturer, MPN, description, order qty, unit price USD at that
quantity, price basis, LCSC stock, stock date)
basis: 'quote' = LCSC's price at this quantity; 'from' = LCSC only showed its lowest (reel)
price, so the price at this quantity is a little higher; 'est.' = typical price."""

N25, N26 = "25 Nov 2026", "26 Nov 2026"


def rng(prefix, a, b):
    return ",".join("%s%d" % (prefix, i) for i in range(a, b + 1))


SPEC_GREEN = ",".join("D%d" % (8 + b * 8 + l) for b in range(10) for l in range(5))
SPEC_YELLOW = ",".join("D%d" % (8 + b * 8 + l) for b in range(10) for l in (5, 6))
SPEC_RED = ",".join("D%d" % (8 + b * 8 + 7) for b in range(10))
C100N = ("C22,C23,C24,C25,C26,C27,C28,C29,C31,C32,C33,C34,C35,C37,C39,C40,C41,C42,C43,"
         "C44,C54,C56,C58,C60,C61,C74,C75,C78,C85")

LINES = [
    # ---- chips
    ("U1", "USBLC6-2SC6", "C7519", "STMicroelectronics", "USBLC6-2SC6", "USB ESD protection, SOT-23-6", 5, 0.10, "est.", 43995, N25),
    ("U2,U3", "TLV62569DBV", "C141836", "Texas Instruments", "TLV62569DBVR", "Buck converter 2 A, SOT-23-5", 5, 0.20, "est.", 497110, N25),
    ("U4", "TLV75533PDBV", "C404027", "Texas Instruments", "TLV75533PDBVR", "LDO 3.3 V 500 mA, SOT-23-5", 5, 0.10, "est.", 72480, N25),
    ("U5", "AP2112K-1.8", "C176944", "Diodes", "AP2112K-1.8TRG1", "LDO 1.8 V 600 mA, SOT-23-5", 5, 0.12, "est.", 34560, N25),
    ("U6,U8", "TPS7A2018PDBV", "C963430", "Texas Instruments", "TPS7A2018PDBVR", "Low-noise LDO 1.8 V, SOT-23-5", 5, 0.2593, "quote", 11200, N25),
    ("U7", "TPS7A2033PDBV", "C2862740", "Texas Instruments", "TPS7A2033PDBVR", "Low-noise LDO 3.3 V, SOT-23-5", 5, 0.2109, "quote", 147005, N25),
    ("U10", "W25Q32JWSSIQ", "C2456252", "Winbond", "W25Q32JWSSIQ TR", "32 Mbit SPI flash, 1.8 V, SOIC-8 208 mil", 1, 1.5823, "quote", 3243, N25),
    ("U11", "74LVC1G04", "C7827", "Texas Instruments", "SN74LVC1G04DBVR", "Inverter, SOT-23-5", 5, 0.10, "est.", 107340, N25),
    ("U12", "74LVC1G157", "C503437", "Nexperia", "74LVC1G157GV,125", "2:1 mux (MCLK select), SOT-23-6", 5, 0.12, "est.", 3330, N25),
    ("U13", "CS43131-CNZ", "C965907", "Cirrus Logic", "CS43131-CNZR", "130 dB DAC + headphone amp, QFN-40 5x5", 1, 3.4539, "from", 14, N26),
    ("U14", "TPS25751S", "C22460852", "Texas Instruments", "TPS25751SRSMR", "USB-C PD controller, VQFN-32 4x4", 1, 1.7494, "quote", 188, N26),
    ("U15", "TCA6408APWR", "C206177", "Texas Instruments", "TCA6408APWR", "I2C I/O expander, TSSOP-16", 1, 0.7109, "quote", 4567, N25),
    ("U16", "IS31FL3737B-QFLS4-TR", "C2940515", "Lumissil (ISSI)", "IS31FL3737B-QFLS4-TR", "12x12 matrix LED driver, I2C, QFN-40 5x5", 1, 3.1039, "from", 26, N26),
    ("U17", "TLV320ADC3120", "C2875075", "Texas Instruments", "TLV320ADC3120IRTER", "2-channel audio ADC (headset mic), WQFN-20 3x3", 1, 3.6968, "from", 31, N26),
    # ---- clocks
    ("X1", "24.576MHz", "C5452664", "SCTF", "SX2M24.576M20F30TNN", "24.576 MHz oscillator 1.62-3.63 V, output enable, 2.5x2.0 mm", 1, 0.42, "est.", 3227, N26),
    ("X2", "22.5792MHz", "C5452663", "SCTF", "SX2M22.5792M20F30TNN", "22.5792 MHz oscillator 1.62-3.63 V, output enable, 2.5x2.0 mm", 1, 0.3945, "quote", 1349, N26),
    ("Y1", "24MHz", "C70590", "YXC", "X322524MOB4SI", "24 MHz crystal 12 pF 10 ppm, 3.2x2.5 mm", 5, 0.10, "est.", 6620, N25),
    # ---- inductors, ferrites, discretes, connectors
    ("L1,L2", "2.2uH", "C237482", "Murata", "DFE252012PD-2R2M=P2", "2.2 uH power inductor, 2520", 5, 0.15, "est.", 4145, N25),
    ("FB1,FB2,FB3", "600R@100MHz", "C85833", "Murata", "BLM18KG601SN1D", "Ferrite bead 600 R, 0603", 50, 0.0165, "quote", 573250, N25),
    ("Q1,Q2", "AO3400A", "C20917", "AOS", "AO3400A", "N-MOSFET 30 V, SOT-23", 10, 0.02, "est.", 773615, N25),
    ("D1,D2", "B5819W", "C8598", "Slkor", "B5819W", "Schottky 40 V 1 A, SOD-123", 20, 0.02, "est.", 12620, N25),
    ("D3,D4", "SMF5.0A", "C151296", "Littelfuse", "SMF5.0A", "5 V TVS, SOD-123F", 5, 0.08, "est.", 5635, N25),
    ("D5,D6,D88", "PESD5V0S1BA", "C19224", "Nexperia", "PESD5V0S1BA,115", "Bidirectional 5 V ESD, SOD-323", 10, 0.05, "est.", 81100, N25),
    ("J2", "3.5mm TRRS", "C2939583", "HOOYA", "PJ-31060", "3.5 mm 4-pole jack with tip switch", 5, 0.2412, "quote", 1550, N25),
    ("J3", "xSYS2 (XTAG)", "C41376042", "hanxia", "HX PZ1.27-2x10P-TP", "2x10 1.27 mm SMD header (debug)", 1, 0.40, "est.", 1095, N25),
    # ---- LEDs: the display (D8-D87) and the status LEDs (D7, D89, D90)
    (SPEC_GREEN + ",D89", "LTST-C191KGKT", "C125098", "Lite-On", "LTST-C191KGKT", "LED 0603 yellow-green 571 nm", 60, 0.0232, "quote", 99080, N25),
    (SPEC_YELLOW, "LTST-C191KSKT", "C125100", "Lite-On", "LTST-C191KSKT", "LED 0603 yellow 591 nm", 30, 0.04, "est.", 51360, N25),
    (SPEC_RED + ",D7", "LTST-C191KRKT", "C125099", "Lite-On", "LTST-C191KRKT", "LED 0603 red 631 nm", 20, 0.0194, "quote", 351500, N25),
    ("D90", "XL-1608UBC-04", "C965807", "XINGLIGHT", "XL-1608UBC-04", "LED 0603 blue (LCSC minimum 100)", 100, 0.0043, "quote", 1689500, N26),
    # ---- capacitors
    ("C1,C12,C15,C18", "10uF", "C15850", "Samsung", "CL21A106KAYNNNE", "10uF 25V X5R 0805", 20, 0.0312, "quote", 1771460, N25),
    ("C3,C5,C68,C69", "22uF", "C45783", "Samsung", "CL21A226MAQNNNE", "22uF 25V X5R 0805", 20, 0.0923, "quote", 541800, N25),
    ("C76", "22uF", "C59461", "Samsung", "CL10A226MQ8NRNC", "22uF 6.3V X5R 0603", 20, 0.0224, "quote", 3015920, N25),
    ("C72,C73", "100uF", "C15008", "Samsung", "CL31A107MQHNNNE", "100uF 6.3V X5R 1206", 10, 0.0924, "quote", 1498600, N25),
    ("C2,C4,C30,C38,C45,C46,C65,C66,C67,C71,C86,C88", "10uF", "C96446", "Samsung", "CL10A106MA8NRNC", "10uF 25V X5R 0603", 20, 0.0487, "quote", 2739540, N25),
    ("C11,C14,C17,C57,C59,C62,C92,C93", "4.7uF", "C69335", "Samsung", "CL10A475KA8NQNC", "4.7uF 25V X5R 0603", 10, 0.0432, "quote", 807730, N25),
    (rng("C", 47, 53) + ",C55", "2.2uF", "C23630", "Samsung", "CL10A225KO8NNNC", "2.2uF 16V X5R 0603", 50, 0.0126, "quote", 832300, N25),
    ("C6,C7,C8,C9,C21,C36,C77,C79,C80,C81,C83,C90,C91", "1uF", "C128624", "YAGEO", "CC0603KRX5R9BB105", "1uF 50V X5R 0603", 20, 0.0197, "quote", 100700, N25),
    (C100N, "100nF", "C1591", "Samsung", "CL10B104KB8NNNC", "100nF 50V X7R 0603", 100, 0.0067, "quote", 2594700, N25),
    ("C19,C20", "22pF", "C1653", "Samsung", "CL10C220JB8NNNC", "22pF 50V C0G 0603", 100, 0.0058, "quote", 958400, N25),
    ("C63,C64", "330pF", "C190577", "FH", "0603CG331J500NT", "330pF 50V C0G 0603", 100, 0.0073, "quote", 30000, N25),
    # ---- resistors, 0603 (100 of each: LCSC's minimum)
    ("R1,R2", "5.1k", "C23186", "UNI-ROYAL", "0603WAF5101T5E", "5.1k 1% 0603", 100, 0.0015, "quote", 12780200, N25),
    ("R3,R6", "200k", "C2907009", "FOJAN", "FRC0603F2003TS", "200k 1% 0603", 100, 0.0015, "quote", 959200, N25),
    ("R4,R5,R21,R22,R23,R26,R44", "100k", "C25803", "UNI-ROYAL", "0603WAF1003T5E", "100k 1% 0603", 100, 0.0030, "quote", 7577200, N25),
    ("R10", "680", "C88607", "FH", "RS-03K6800FT", "680R 1% 0603", 100, 0.0024, "quote", 318700, N25),
    ("R11", "1M", "C22935", "UNI-ROYAL", "0603WAF1004T5E", "1M 1% 0603", 100, 0.0018, "quote", 1771100, N25),
    ("R12,R13,R27,R28,R29,R30,R31,R33,R34,R35,R37", "10k", "C98220", "YAGEO", "RC0603FR-0710KL", "10k 1% 0603", 100, 0.0023, "quote", 3942800, N25),
    ("R14,R15,R18,R19,R20,R25", "33", "C23140", "UNI-ROYAL", "0603WAF330JT5E", "33R 5% 0603 (series resistors)", 100, 0.0020, "est.", 908000, N25),
    ("R16,R17", "4.7k", "C23162", "UNI-ROYAL", "0603WAF4701T5E", "4.7k 1% 0603", 100, 0.0028, "quote", 3695600, N25),
    ("R24", "22", "C2907129", "FOJAN", "FRC0603J220 TS", "22R 5% 0603 (series resistor)", 100, 0.0009, "quote", 3085800, N25),
    ("R32", "82k", "C310289", "FH", "RS-03K8202FT", "82k 1% 0603", 100, 0.0026, "est.", 15000, N25),
    ("R36", "15k", "C2906995", "FOJAN", "FRC0603F1502TS", "15k 1% 0603", 100, 0.0015, "quote", 3795100, N25),
    ("R38,R39", "1.5k", "C22843", "UNI-ROYAL", "0603WAF1501T5E", "1.5k 1% 0603", 100, 0.0020, "est.", 982300, N25),
    ("R40", "470", "C23179", "UNI-ROYAL", "0603WAF4700T5E", "470R 1% 0603", 100, 0.0018, "est.", 978300, N25),
    ("R41", "47k", "C25819", "UNI-ROYAL", "0603WAF4702T5E", "47k 1% 0603", 100, 0.0016, "est.", 440000, N25),
    ("R42", "2.2", "C2780098", "UNI-ROYAL", "NQ03WAF220KT5E", "2.2R 1% 0603", 100, 0.0022, "quote", 5000, N25),
    ("R43", "33k", "C4216", "UNI-ROYAL", "0603WAF3302T5E", "33k 1% 0603", 100, 0.0020, "est.", 2073600, N25),
    ("R45", "2.2k", "C4190", "UNI-ROYAL", "0603WAF2201T5E", "2.2k 1% 0603", 100, 0.0019, "quote", 1607400, N25),
    ("R46", "22k", "C2907015", "FOJAN", "FRC0603F2202TS", "22k 1% 0603", 100, 0.0016, "quote", 911300, N25),
]

# not LCSC parts: bought separately (reference: DigiKey, read on 25 Nov 2026)
USER = [
    ("U9", "XU316-1024-QF60A-C24", "XMOS", "XU316-1024-QF60A-C24", "xcore.ai USB audio processor, QFN-60 7x7 (QF60A: 1.8 V I/O)",
     1, "880-XU316-1024-QF60A-C24-ND", "EUR 8.29", 436, "LCSC only has the QF60B (3.3 V I/O on three sides), which doesn't fit this board"),
    ("J1,J4", "USB_C_Receptacle", "Amphenol ICC", "124019772112A", "USB-C receptacle, USB 2.0, IPX8 sealed",
     2, "664-124019772112ACT-ND", "CHF 1.57", 19403, "not sold by LCSC"),
    ("SW1,SW2,SW3,SW4,SW5", "SW_Push", "C&K", "KSC741J LFS", "Sealed tact switch IP67, 6.2x6.2 mm, 390 gf",
     5, "CKN10309CT-ND", "CHF 0.51", 27099, "not sold by LCSC"),
]
NOT_PLACED = {"H1", "H2", "H3", "H4"}            # mounting holes


def by_ref():
    """ref -> ('lcsc', line) or ('user', line); asserts each placed part sits on exactly one line"""
    out = {}
    for ln in LINES:
        for r in ln[0].split(","):
            assert r not in out, r
            out[r] = ("lcsc", ln)
    for ln in USER:
        for r in ln[0].split(","):
            assert r not in out, r
            out[r] = ("user", ln)
    return out
