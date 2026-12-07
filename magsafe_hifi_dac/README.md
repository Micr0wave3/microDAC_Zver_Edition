# MagSafe Hi-Fi USB-C DAC — rev 3.2 board, firmware 3.5

A bus-powered USB-C headphone DAC on a 64 × 95 mm board, about the size of Apple's MagSafe
wallet, with one 3.5 mm stereo output. It's built for IEMs and earbuds. Rev 2.1 keeps the
XMOS + CS43131 signal path of rev 2.0 and cuts the parts cost to about 28 CHF for one
hand-soldered board, so the whole build including the PCB stays under 50 CHF.
Rev 2.2 adds a cut-out in the bottom-left corner that holds the headphone plug inside the
board outline, and moves the USB-C connector to the centre of the bottom edge.
Rev 2.3 adds five media buttons (volume up/down, play/pause, previous, next) that work through
a trouser pocket, and fixes the debug header to the XMOS XTAG 4 pinout.
Rev 2.4 adds **charge-through**: a second USB-C port for a 5 V charger, so the phone charges
while you listen (TI TPS25751 USB-C power controller). It also adds an RGB status LED, ESD
protection on the headphone outputs, and a jack with a plug-detect switch, and the firmware
gains pause-on-unplug, a DAC volume trim, EQ presets, headphone crossfeed, DSD over DoP,
automatic output range for the headphones' impedance, and idle power-down.
Firmware 2.5 (same board) moves the phone's volume into the DAC, runs the DSP on three
dedicated XMOS cores at every sample rate, remembers settings per headphone in flash, and adds
hearing-safety limits with a listening-dose meter, loudness, a commute compressor, a
head-model crossfeed, the DAC's five filters, and a USB dev console with a test generator and
meters (see *Firmware*).
Rev 2.5 adds a **spectrum display**: 80 small LEDs in the right column under the keys, ten
octave bands from 31 Hz (top) to 16 kHz (bottom) by eight levels, green, yellow and red at the
board edge, driven by an IS31FL3733B matrix LED driver on the I²C bus. Hold NEXT + PREV for
5 s to turn it on or off (firmware 2.6). The key traces now run straight down into the
pull-up row.
**Rev 3.0 is made to go out in the rain.** Both USB-C sockets are IPX8
sealed Amphenol parts, the five keys are IP67 C&K KSC7 switches in a cross at the top left, and
a slim aluminium case (`case/`) closes it all up with soft TPU keys and clear windows over the
display and the XMOS. The jack is now **4-pole (CTIA)**: a TI TLV320ADC3120 records the
headset's mic for calls (one USB input channel) and reads its remote's buttons, which reach
the phone as media keys, with the voice assistant on a long press (firmware 3.0). The spectrum
display is spread out over the right half (2.35 mm across, 3.8 mm down), parts moved in from
the board edge where the case's seal runs, and the silkscreen carries your own labels again.
**Rev 3.1 is for soldering by hand.** Nothing on it is smaller than 0603 (1.6 × 0.8 mm) any
more: 42 resistors, 48 capacitors, a ferrite bead and the 80 display LEDs went from 0402 to
0603, and the three small ESD diodes from SOD-523 to SOD-323 (174 parts in all). The chips,
connectors, keys and display stay where they were; the bigger passives were re-placed round
them and the board re-routed. No part pad comes closer than 2 mm to the board edge (the
connectors apart), and the board still drops into the rev 3.0 case unchanged.
**Rev 3.2 is bought from LCSC.** Every part except the XU316, the two sealed USB-C sockets and
the five sealed keys (you buy those yourself) is now an LCSC part that was in stock when it went
on the board. Four parts changed for that: the display driver is the **IS31FL3737B** (QFN-40
5 × 5 mm; the IS31FL3733B isn't at LCSC), the audio oscillators are **SCTF SX2M** parts (same
footprint as the Kyocera ones), the RGB status LED is now **three 0603 LEDs** (red, green,
blue), and each 15 µF DAC reference capacitor is a **10 µF + 4.7 µF pair of 0603s**. The signal
path, the clocks' scheme and the low-noise supplies are unchanged. Firmware 3.1 drives the new
display driver. The status LEDs moved 2.7 mm towards the keys, so the rev 3.0 case's LED window
no longer lines up: you're designing the case round this board (`magsafe_hifi_dac_board.step`).
**Firmware 3.2** (same board) adds a **WebUSB control page** (every setting from Chrome on a
computer or an Android phone), **upsampling** to 352.8 / 384 kHz that you can switch on and
off, a **hearing test** that makes a **personal EQ** per ear, ten custom EQ bands, a
**speakers-in-a-room** crossfeed, **call mic clean-up** (high-pass, noise gate, automatic
level), six **display modes** with overlays, and a **self-measurement** through a loopback plug
(frequency response, THD+N, noise; see *Firmware*). **Firmware 3.3** adds a standard **USB MIDI
port** that carries the same controls, and an **iPhone app** (`firmware/tools/ios`) that does
everything the control page does; GitHub builds it on one of its Macs and you install it from
Windows. **Firmware 3.4** puts the spare processing to work: a **convolution engine** (measured
rooms, and headphone correction designed from AutoEQ data as long FIR filters, four slots in
flash), **tape, tube and vinyl** character, **neural noise suppression** (RNNoise) on the headset
mic during calls, **conversation awareness** (the music goes down while you talk, and you can hear
the room) with a call **sidetone**, and four **games** on the LED display (snake, tetris, pong and
a rhythm game that follows the beat of your music), with their sounds in the headphones.
**Firmware 3.5** converts **DSD to PCM** on the chip, so DSD goes through the EQ, the personal EQ,
the limiters and the listening-dose meter like any other music (or, switched off, the DAC decodes
it natively, bit-perfect, as before).

```
iPhone ──USB-C──▶ ESD ──▶ XMOS XU316 ──I²S──▶ Cirrus CS43131 ──▶ ESD ──▶ 3.5 mm TRRS
   ▲  (J1, IPX8)          (USB Audio 2.0,  ◀─┐  (32-bit DAC + ground-centred    (tip switch:
   │                       asynchronous)     │   headphone amp, no output caps)  plug detect)
   │                                         └── TI TLV320ADC3120 ◀── mic + remote keys (rev 3.0)
   │                          ▲    │ I²C                ▲
   │                          │    ├──▶ TCA6408A ──▶ status LEDs (red, green, blue)
   │                          │    ├──▶ IS31FL3737B ──▶ 10 × 8 LED spectrum display (rev 2.5)
   │ 5 V                      │    ▼
   └──── TI TPS25751 ◀──── 5 V charger (J4, optional)
         (phone port: sink from the phone, or 5 V source to it while a charger is on J4)

         MCLK: 24.576 MHz / 22.5792 MHz oscillators
         (one drives MCLK at a time, chosen per sample-rate family)
```

## Why these parts

| Block | Part | Why |
|---|---|---|
| USB audio | XMOS XU316-1024-QF60A | The reference USB Audio 2.0 engine in high-end DACs. Asynchronous mode: the DAC clock is the board oscillator, and the phone is told how fast to send data, so USB clock jitter never reaches the DAC. Up to 32-bit / 384 kHz. |
| DAC + amp | Cirrus Logic CS43131 | 130 dB dynamic range, −115 dB THD+N, 32-bit, up to 384 kHz ([Cirrus](https://www.cirrus.com/products/cs43131)). The headphone amp is built in and ground-centred, so there are no output coupling capacitors in the signal path. Class H supply tracking keeps the noise floor low at IEM listening levels. |
| Audio clocks | 2 × SCTF SX2M quartz oscillators (24.576 and 22.5792 MHz, 1.62–3.63 V, 2.5 × 2.0 mm; rev 3.2) | One oscillator per sample-rate family. 44.1/88.2/176.4/352.8 kHz and 48/96/192/384 kHz each play from an exact integer clock, so there is no rate conversion or fractional PLL. The idle oscillator's output is switched off (high impedance, held low by a 100 k resistor), so only one clock is on the board's lines. Up to rev 3.1 the Kyocera KC2520 parts also stopped the idle one (standby); LCSC doesn't sell those. |
| Analog supplies | 3 × TI TPS7A20 | Low-noise LDOs (7 µV RMS, 95 dB PSRR at 1 kHz) for the DAC's analog core (1.8 V), its headphone amp (3.3 V) and the oscillators (1.8 V). |
| Digital supplies | 2 × TI TLV62569 bucks, TLV75533, AP2112K-1.8 | 1.8 V I/O, 0.9 V XMOS core, 3.3 V USB PHY, 1.8 V DAC charge pump. The bucks never feed anything analog. |
| Charge-through (rev 2.4) | TI TPS25751S | USB-C / PD controller with a built-in 5 V 3 A source switch. On the phone port it is a normal sink (the phone powers the DAC through two small FETs); with a charger on J4 it swaps to source and passes the charger's 5 V to the phone while the phone stays the USB host. Fully documented, and it boots safely as a sink before it is configured. |
| Status LEDs (rev 2.4; three LEDs since rev 3.2) | TI TCA6408A + Lite-On LTST-C191KRKT red, LTST-C191KGKT green, XINGLIGHT XL-1608UBC-04 blue (0603) | The XU316's pins run at 1.8 V, too low to light a green or blue LED, so a small I²C I/O expander with a 3.3 V output side drives them from the existing I²C bus. No XMOS pins needed. |
| Sealed ports and keys (rev 3.0) | Amphenol 124019772112A USB-C, C&K KSC741J | IPX8 USB-C sockets with their own rubber seal flange, which the case presses against its wall, and IP67 6.2 mm keys with a firm 390 gf click under TPU caps. Ordinary sockets and tact switches let water straight through. |
| Headset mic + remote (rev 3.0) | TI TLV320ADC3120 | A 2-channel audio ADC with its own mic bias, an I²S output that follows the DAC's clocks (its PLL locks to the bit clock, no MCLK needed) and an I²C port on the existing bus. One channel records the mic; the other, DC-coupled, sees the remote's buttons as voltage steps. |
| Spectrum display (rev 2.5) | Lumissil IS31FL3737B (rev 3.2; IS31FL3733B before) + 80 × 0603 LEDs (Lite-On LTST-C191KGKT green, -KSKT yellow, -KRKT red; 0603 since rev 3.1) | A 12 × 12 matrix driver with its own constant-current sources and an I/O voltage pin (1.8 V to VCC), so it hangs off the 1.8 V I²C bus at address 0x50 and needs no XMOS pin. It can scan at 26.7 kHz, above the audio band. The display only switches LEDs on and off, 16 bytes a frame, so 40 frames a second take about 6 % of the 100 kHz bus. |

FLAC from the phone arrives bit-exact at the DAC: the firmware offers 16-, 24- and 32-bit
streams at every rate from 44.1 to 384 kHz, so iOS never has to resample or requantise.
Volume is set on the phone, from the phone's own buttons or the DAC's, and applied inside the
CS43131, so the samples themselves arrive untouched at any volume. (EQ, crossfeed and the other
processing, when you switch them on, change the audio; with all of it off the path stays
bit-exact.)

## Cost (one board, you solder it)

`magsafe_hifi_dac_parts_order.csv` is the shopping list, with order numbers, order quantities
and line prices. **Every LCSC part on the board was in stock at LCSC when it went on the board**:
the whole list was checked on LCSC's own stock pages on 25 November 2026, and the four new rev 3.2
parts and every line with fewer than 1,000 in stock again on 26 November 2026. Prices marked
*from* are LCSC's lowest (reel) price, so one costs a little more; *est.* lines are typical
prices. Check both at checkout.

| | CHF |
|---|---|
| LCSC, 58 lines: chips 16.65 (CS43131, TPS25751, IS31FL3737B, TLV320ADC3120, regulators, flash, logic), clocks 1.08, LEDs 2.79, capacitors 6.75, resistors 2.90, the rest 3.83 (jack, header, inductors, ferrites, diodes, FETs) | 34.00 |
| You: XU316, the two sealed USB-C sockets, the five sealed keys (at DigiKey's prices) | 13.35 |
| **Parts** | **47.34** |
| PCB fabrication + delivery (your figure) | 15.00 |
| **Total** | **62.34** (rev 3.1: 64.77) |

- **The cheapest part that does the job, except in the audio path.** Passives are the cheapest
  in-stock LCSC part of the right value, rating and size (often not the big brands); the chips
  that shape the sound (CS43131, the TPS7A20 low-noise regulators) stay. Two choices cost more
  on purpose: the IS31FL3737B (from 3.10 USD) instead of the IS31FL3733 without the B (1.47 USD,
  2,268 at LCSC), because the plain IS31FL3733 scans its LEDs at about 7.8 kHz, right in the
  audio band, where the B versions can scan at 26.7 kHz; and the headset ADC from LCSC (from
  3.70 USD, DigiKey has it for 3.18 CHF) so the whole order stays at one shop.
- **Four LCSC lines are low** (26 November 2026): the CS43131 (14), the IS31FL3737B (26), the
  TLV320ADC3120 (31) and the TPS25751 (188). Order those first. If one is gone, DigiKey has all
  four (598-2473-ND CS43131-CNZ about 15 CHF, IS31FL3737B-QFLS4-TR, 296-TLV320ADC3120IRTERCT-ND
  3.18 CHF, 296-TPS25751SRSMRCT-ND 2.06 CHF), and you'd add them to the order for your own parts.
- **Delivery is extra.** LCSC shows its delivery price at checkout; it costs least when the parts
  ship with the JLCPCB boards. Where you buy your three parts is up to you: at DigiKey or Mouser
  Switzerland an order under 70 CHF adds 23 CHF delivery (Farnell 11.99 CHF under 75 CHF, but it
  doesn't list these three).
- **The case is not included** (you're designing your own; the rev 3.0 case in `case/` was made
  for rev 3.0/3.1).
- Also not included: Swiss VAT and a solder stencil (about 6–7 CHF from JLCPCB with the boards).

## What's in this folder

| Path | Contents |
|---|---|
| `magsafe_hifi_dac_kicad.zip` | **The KiCad project on its own: unzip it and open `magsafe_hifi_dac.kicad_pro`** (KiCad 7, 8, 9 or 10) |
| `magsafe_hifi_dac.kicad_pro/.kicad_sch/.kicad_pcb` | KiCad 7 project: schematic and 4-layer board |
| `magsafe_hifi_dac.kicad_sym`, `magsafe_hifi_dac.pretty/` | Project symbols (XU316, CS43131, 74LVC1G157, TPS25751S, TCA6408A, IS31FL3737B, TLV320ADC3120), the XU316, flash, USB-C and button footprints, the back artwork footprint |
| `magsafe_hifi_dac_board.step` | **The populated rev 3.2 board as a STEP model** (KiCad 10, every part's model): the starting point for your case. The board's top-left corner is at the origin with y pointing up, so the board lies at y 0 to −95 (the USB-C noses reach −97.75); the back of the PCB is at z = 0, its top face at z = 1.6, the tallest part reaches z = 6.6 |
| `magsafe_hifi_dac.3dshapes/` | STEP models for every part on the board |
| `jlcpcb/` | **Ready-to-upload JLCPCB package**: gerbers zip (bare board), plus BOM and CPL in JLC's formats in case you ever want JLC to assemble it |
| `magsafe_hifi_dac_parts_order.csv` | Parts shopping list with prices and the cost check (LCSC + the three parts you buy yourself) |
| `parts/` | `magsafe_hifi_dac_order_LCSC.csv` (every LCSC part of one board, for LCSC's BOM Tool) and `magsafe_hifi_dac_user_sourced.csv` (the XU316, USB-C sockets and keys, with DigiKey references); see *Buying the parts* |
| `fab/` | Generic gerbers + drill (zipped) and pick-and-place file for other fabs |
| `magsafe_hifi_dac_BOM.csv` | Bill of materials with part numbers |
| `docs/` | Schematic PDF, top assembly drawing, board renders (`render_3d.png`, `render_3d_top.png`, `render_3d_bottom.png` from KiCad 10, black mask), `preview_top.png` (silkscreen), `copper_layers.png`, `outline_notch_usb.png` (dimensioned outline) |
| `case/` | **Rev 3.0 case**, kept for reference (made for rev 3.0/3.1; on rev 3.2 the status LEDs sit 2.7 mm higher than its LED window): STEP files for the CNC parts, STEP + STL for the printed ones, drawings, renders and its own `README.md` (seals, hardware, assembly) |
| `firmware/` | XMOS USB Audio 2.0 application for this board (firmware 3.2); `firmware/tools/webusb/index.html` (**the control page**), `firmware/tools/ios/` (**the iPhone app**, with its cloud build), `firmware/tools/magsafe_ctl.py` (USB dev console), `firmware/tools/gen_ups_fir.py` (upsampling filters), `firmware/tools/bin2h.py`, `firmware/patches/` (lib_xua's audio hub with the upsampling hooks, and its MIDI task), `firmware/test/` (host tests), `firmware/docs/tps25751_config.md` (settings for TI's TPS25751 tool) |
| `gen/` | The Python scripts that generated the schematic, footprints, board, 3D models and case (`rev30_*.py`, `case_rev30.py`); the rev 3.1 re-layout is `rev31_a.py` (bigger footprints) → `rev31_b.py` (display) → `rev31_c.py` (placement) → `rev31_d.py` (rip-up) → routing and repairs (`rev31_fr.py`, `rev31_maze.py`, `rev31_f/keys/u17/dac/ripfor.py`) → `rev31_silk.py`, `sync_board.py`, `rev31_finish.py`; `rev31_casecheck.py` checks the fit in the rev 3.0 case. Rev 3.2: `rev32_u16.py` (display driver), `rev32_leds.py` (status LEDs), `rev32_filt.py` + `rev32_filt_fix.py` (DAC reference capacitors), then `rev31_maze.py`, `rev31_tidy.py`, `rev31_stitch.py` and the finishing scripts; `lcsc_parts.py` (where every part comes from) → `rev32_bom.py` (order lists) and `jlc_export.py` |

## Board

- 64 × 95 mm, 6 mm corner radius, 1.6 mm, 4 layers. All parts on the top; the back is flat
  and carries the MagSafe ring outline (centred 35 mm from the top edge, clear of the
  cut-out) so a magnetic ring sticker or MagSafe wallet shell lines up.
- Stack-up: **F.Cu** signals · **In1** solid ground · **In2** ground with a 0.9 V core pour under the
  XU316 and two 5 V pours for the charge-through paths (rev 2.4) · **B.Cu** short signal hops +
  ground pour.
- Made for JLCPCB's 4-layer process (0.1 mm track/space, 0.25 mm drill, 0.5 mm via pads).
  The USB pair is 0.25 mm / 0.15 mm gap over In1, about 90 Ω on JLC04161H-7628.
- **Plug cut-out:** a 12 × 38 mm notch in the bottom-left corner (1 mm inside-corner radii).
  The 3.5 mm jack sits on the left edge just above it, with its mouth facing down into the
  notch, so a straight plug lies entirely inside the board outline. The jack's barrel sticks
  2 mm into the notch; in the case it ends just inside the notch wall, behind a TPU lip seal.
- **USB-C** is centred on the bottom edge (x = 32 mm), so the cable leaves straight down the
  middle of the phone instead of bending sideways. This is the phone port (J1, *./1NT3RFAC3*).
  Rev 3.0 makes both sockets Amphenol 124019772112A: IPX8, two staggered rows of pads, a rubber
  seal flange at the board edge and a metal nose that sticks 2.75 mm out (it ends flush with
  the case). The inner pad row can't be reached past the outer one, so its pins tie to their
  twins between the rows (VBUS, D+) or drop through vias under the row (D−, CC2).
- **Charger port (rev 2.4).** A second USB-C socket (J4, *./CHARGE_PORT*, *ЗАРЯДКА ТУТ*) sits on
  the bottom edge 14 mm left of J1 (centre x = 18 mm), so two ordinary plug overmolds fit side
  by side. It is power only: 5.1 kΩ on each CC pin asks any USB-C or USB-A-to-C charger for
  plain 5 V, and the data pins are not connected. See *Charge while listening* below.
- **Protection (rev 2.4).** An SMF5.0A TVS diode on each VBUS (D3 phone side, D4 charger side),
  the USBLC6 on the USB data pair as before, a Schottky clamp on the phone VBUS that TI asks
  for (D1), and a bidirectional ESD5B5.0 diode on each headphone output (D5 on HP_L, D6 on HP_R)
  right at the jack. Each ESD diode adds about 32 pF, which a headphone amplifier output
  doesn't notice.
- **4-pole jack with plug detect (rev 3.0).** J2 is a PJ-31060 (KiCad's PJ31060-I footprint,
  LCSC's HOOYA PJ-31060): tip = left, ring 1 = right, ring 2 = ground, sleeve = mic (CTIA, the
  wiring of every current phone headset), plus a normally-closed tip switch. The switch pulls the
  HP_DET line of the CS43131 (47 kΩ pull-up R41 to 3.3 V), so the DAC itself sees the plug come
  and go, and the firmware pauses the phone when you pull the IEMs out. A 3-pole (TRS) plug
  works too: its sleeve grounds the mic contact, and the firmware then leaves the mic off.
- **Headset mic and remote (rev 3.0, U17).** A TI TLV320ADC3120 just right of the jack. Its
  MICBIAS (2.75 V) feeds the sleeve through R45 (2.2 kΩ); channel 2 records the mic through
  C80 / C81 (AC-coupled); channel 1 watches the same contact DC-coupled through R46 (22 kΩ),
  where the remote's buttons show up as steps (0 Ω play, 135 Ω assistant, 240 Ω vol+, 470 Ω
  vol−). D88 protects the line. The ADC is an I²S target on the DAC's bit and frame clocks, its
  data goes to the XU316 (X1D34), and it shares the I²C bus.
- **Status LEDs (rev 2.4; three 0603 LEDs since rev 3.2).** Red D7, green D89 and blue D90 in a
  row 1.47 mm apart (x 58.56 / 60.03 / 61.50 mm, 66.3 mm from the top) straight under their
  driver, a TI TCA6408A I²C expander (U15) on the existing I²C bus, so they need no XMOS pin. Each
  LED's cathode goes straight to its expander pin; its resistor (R38–R40, below it) sits on the
  anode side to 3.3 V, about 1 mA each. Up to rev 3.1 this was one Cree CLV1L RGB LED 2.7 mm
  lower.
- A 2 × 10 1.27 mm xSYS2 header (J3) is for the XMOS XTAG debugger and first-time flashing.
  Rev 2.3 wires it to XMOS's XTAG 4 pinout: pin 1 VREF (1.8 V), even pins 2–10 TMS, TCK, TDO,
  TDI, RST_N, pin 11 the xLINK VREF, pins 12–18 the 2-wire xSCOPE link, odd pins 3–19 ground,
  pin 20 not connected. Rev 2.2 had every odd/even pair swapped.
- **Media buttons (rev 2.3; sealed in rev 3.0).** Five C&K KSC741J switches (6.2 × 6.2 mm, IP67,
  actuator 4.3 mm high, firm 390 gf click) in a cross at the top left, 8.5 mm apart: vol+ on
  top (*ГРОМЧЕ*), vol− at the bottom (*ТИШЕ*), previous left (*НАЗАД*), next right (*ВПЕРЁД*),
  play/pause in the middle. The front faces away from the phone (the back says *this side
  faces the phone*), so they can be found and pressed through a pocket, and through the case's
  TPU keys. Each switch pulls an XU316 pin low against a 10 kΩ pull-up to 1.8 V (R27–R31). The phone sees them as a
  standard USB media-key keyboard (HID consumer control): no app needed on iOS or Android.
  Rev 2.4 adds button combinations for the DAC's own settings (see *Firmware*). Rev 2.5 runs
  the five key traces straight down in parallel lanes, 1.4 mm apart, into the pull-up row,
  with one short 45° jog each just under the keys; NEXT crosses under the vol− key to join them.
- **Spectrum display (rev 2.5, rev 3.0 *./V1SUAL1S3D_SP3CTRUM*).** 80 LEDs (0603 since rev 3.1)
  in a 10 × 8 grid, 2.35 mm across and 3.75 mm down over the right half (LED centres x 44.9–61.35,
  y 8.5–42.25 mm, all inside the case's display window); the driver sits just under it (*ТУТ ДРАЙВЕР ВИЗУАЛИЗАТОРА*). Each row
  is an octave band, 31 Hz at the top to 16 kHz at the bottom; each column is a level, so a bar
  grows from the keys' side towards the board edge: five yellow-green LEDs, two yellow, one red.
  The IS31FL3737B (U16, QFN-40 5 × 5 mm; rev 3.2, the IS31FL3733B in QFN-48 6 × 6 mm before)
  sits under the grid. Its pins come in the same order as the 3733B's, so the wiring is the
  same: cathodes of each column share a top-side trace beside the LEDs, fanned straight into
  U16's top pins (SW1–SW8); the anode of each LED drops through a via under it to a bottom-side
  trace per row (CS1–CS10), which runs out to the left, down ten bottom lanes and back up to a
  via column next to U16 (CS1–CS5 enter its left side, CS6–CS10 its bottom side). The LED
  current comes from +5V through R42 (2.2 Ω) into C76 (22 µF), so the scan pulses stay on the
  right side of the board, away from the DAC; PVCC pin 19 reaches it through a small In2
  island, pin 26 and VCC through C77. R43 (33 kΩ) sets 840 / 33 k = 25 mA peak per LED at full
  global current.
- Mounting hole H3 (bottom left) moved to x 14.6, y 80.4 mm to make room for J4. The other
  three are where they were.
- **Edge band (rev 3.0, tightened in rev 3.1).** No pad of any part comes closer than 2.0 mm
  to the board edge; the closest are D90 and R40 (2.03 mm), U15 (2.12 mm) and the LED grid's
  right column (2.18 mm). Rev 3.1 moved U15 0.5 mm and D7 0.2 mm in and the LED grid 0.3 mm
  left. Only the connectors (J1, J4, the
  jack J2) and the mounting holes sit at the edge, by design. No part sits under the case's
  four lid bosses.

### Charge while listening (rev 2.4)

```
 charger ──J4── VBUS_CHG ──D2──┐
                │              ├── VSYS ──FB1── +5V ── board regulators
                │      Q1+Q2 ──┘  (sink path, off while charging)
                │        │
                └──U14 ──┴── VBUS_PHONE ──J1── phone
                 (TPS25751: internal 3 A, 5 V switch from J4 to the phone)
```

- **No charger:** U14 (TI TPS25751S USB-C PD controller) is a sink. The phone powers the board
  through the back-to-back FETs Q1/Q2, exactly as in rev 2.3.
- **Charger on J4:** D2 takes over the board's supply straight from the charger. The firmware
  sees the charger on U14's GPIO1 (R35/R36 divider) and asks U14 for a USB PD power-role swap:
  U14 then becomes the 5 V source and passes the charger's 5 V to the phone through its
  internal 3 A switch, while the phone stays USB host and keeps playing. The phone charges at
  5 V, up to 1.5 A as configured (about 7.5 W, a slow but useful top-up). Use a charger rated
  for at least 2 A at 5 V (nearly every USB-C charger gives 3 A at 5 V): it feeds the phone and
  the board together.
- Plugging the phone into J4 by mistake does no harm: it just powers the board, with no audio,
  because J4 has no data lines.
- **Charger removed:** the board loses its supply for a moment, resets, and the phone powers
  it again within a second or two (see *Check before you order*).
- U14 has no flash. It boots in *AlwaysEnableSink* (set in hardware by the R32/R33 divider on
  ADCIN1), so the board works as a plain phone-powered DAC with no configuration at all. For
  charge-through the XMOS loads a configuration image into U14 at every power-up; you make that
  image once with TI's free web tool (`firmware/docs/tps25751_config.md`).

## Buying the parts

**One LCSC order, plus three parts you buy yourself.**

- `parts/magsafe_hifi_dac_order_LCSC.csv` (58 lines): upload it at LCSC's *BOM Tool* and map
  *Quantity* and *LCSC Part Number*. It buys every LCSC part of one board, with spares on the
  small parts and LCSC's minimum quantities (100 of each resistor value, 20–100 of most
  capacitors, 100 of the blue LED). Each line shows the stock on the day it was checked and the
  price; the *Note* column flags the four lines with very little stock.
- `parts/magsafe_hifi_dac_user_sourced.csv` (3 lines): the XU316-1024-QF60A-C24 (U9), the two
  Amphenol 124019772112A sealed USB-C sockets (J1, J4) and the five C&K KSC741J LFS sealed keys
  (SW1–SW5), with DigiKey part numbers for reference. LCSC doesn't sell them (its only XU316 is
  the QF60B, which needs 3.3 V I/O on three sides where this board has 1.8 V).

`gen/lcsc_parts.py` says where every part comes from; `gen/rev32_bom.py` writes both files and
the cost sheet, and `gen/jlc_export.py` the JLCPCB BOM from the same list, so the BOM, the order
and the board agree. Where the rev 3.1 BOM had an out-of-stock LCSC number, rev 3.2 has the
in-stock part of the same value, rating and size on the board itself:

- 10 µF and 4.7 µF 0603: Samsung CL10A106MA8NRNC (C96446) and CL10A475KA8NQNC (C69335), both
  25 V X5R. 1 µF 50 V: YAGEO CC0603KRX5R9BB105 (C128624). 100 nF 50 V X7R: Samsung
  CL10B104KB8NNNC (C1591). 330 pF C0G: FH 0603CG331J500NT (C190577), the cheaper one.
- Resistors 200 k, 680 Ω, 10 k, 22 Ω, 82 k, 15 k, 2.2 Ω, 22 k: FOJAN, FH, YAGEO or UNI-ROYAL
  parts (all 0603, 1 %, except the 22 Ω and 33 Ω series resistors at 5 %).
- Flash: W25Q32JWSSIQ TR (C2456252); DAC: CS43131-CNZR (C965907): the same chips on reels.
- New in rev 3.2: IS31FL3737B-QFLS4-TR (C2940515), SCTF SX2M24.576M20F30TNN (C5452664) and
  SX2M22.5792M20F30TNN (C5452663), XINGLIGHT XL-1608UBC-04 blue LED (C965807); the red and green
  status LEDs are the display's LTST-C191KRKT and LTST-C191KGKT; the 15 µF capacitors are
  10 µF + 4.7 µF pairs of the 0603s above (C45 + C92, C46 + C93).

## Building one

1. Order the bare boards from JLCPCB (`jlcpcb/README_JLCPCB.md`): 4 layers, 1.6 mm, ENIG,
   JLC04161H-7628 stack-up. Add a stencil.
2. Order the parts: upload `parts/magsafe_hifi_dac_order_LCSC.csv` at LCSC, and buy the three
   lines of `parts/magsafe_hifi_dac_user_sourced.csv` wherever suits you. If LCSC has run out
   of one of the four low-stock chips, see *Cost* for where else to get it.
3. For charge-through, make the TPS25751 configuration image once (see *Firmware*). The board
   plays without it.
4. Solder (see *Hand assembly* below), flash the firmware, plug the DAC into the phone with a
   USB-C cable, and plug in your IEMs or a headset. To charge while listening, plug a 5 V USB-C
   charger into the *./CHARGE_PORT* port.
5. For the case: you're designing it round `magsafe_hifi_dac_board.step`. The rev 3.0 case in
   `case/` (two CNC aluminium parts, four printed TPU / PETG parts, three windows) shows how the
   seals, keys and windows were done; on rev 3.2 its LED window misses the status LEDs.

## Adding your own silkscreen artwork

The board is finished: you only need to add artwork and make fresh gerbers.

1. Unzip `magsafe_hifi_dac_kicad.zip` and open `magsafe_hifi_dac.kicad_pro`.
2. Turn a logo or drawing into silkscreen with KiCad's **Image Converter** (from the project
   window): load a PNG, set the size in mm, choose *Front silk screen* or *Back silk screen*,
   and *Export to Clipboard*. Then paste it in the PCB editor (Ctrl+V).
   Ready-made: `art/no_future.svg` / `.png` is your artwork dithered for the whole back
   (0.25 mm dots, kept clear of the edges, the plug notch and the exposed holes), and the
   footprint `magsafe_hifi_dac:Art_no_future_Back` holds the same art already on the back
   silkscreen, mirrored correctly. Add it with *Place → Add Footprint*, open its properties
   (E), set the position to X 132 mm, Y 97.5 mm (the board centre), and leave it on the front
   side: don't flip it. Delete the MagSafe ring guide and back texts first if you don't want
   them printed over the art. `silk_art.py` in `gen/` makes the same from any picture.
   The gold waveform artwork from rev 2.2 is gone: the buttons sit in that band.
   To sketch art first: `art/canvas/` has both sides rendered with black solder mask at exactly
   40 px per mm (2560 × 3800 px = the 64 × 95 mm outline box), each as seen when you look at
   that side, plus a transparent overlay per side (red: silk won't print there; amber: under a
   part). `silk_art.py` reads a drawing made on that canvas directly.
3. The front already carries your own labels, fitted again round the rev 3.2 parts
   (`gen/rev31_silk.py` fits each one into the free space round its part): *PARAKHNEVICH_DESIGN*,
   *POWERED BY: XMOS XU316*, *CS43131 / REV3.2*, *PROJECT_MICRODAC*, *DEVKIT_REV3.2*, the key names *ГРОМЧЕ*,
   *ТИШЕ*, *НАЗАД*, *ВПЕРЁД*, *./V1SUAL1S3D_SP3CTRUM*, *ТУТ ДРАЙВЕР ВИЗУАЛИЗАТОРА*, *ТУТ МОЗГ*
   (the arrow points at the XMOS from above), *./CHARGE_PORT* with *ЗАРЯДКА ТУТ*, *./1NT3RFAC3*,
   *./DBU6*, and the warning *./PLUG_1N_3AR2_H3RE / NO_LARGE_LOAD_EARS / IT_WILL_BLOW_UP* by the
   jack, with the jack's pin-out (*CTIA: L / R / GND / MIC*). The two port labels run up the
   left edge, the only free strip near J4. In the case, the windows show the display labels and
   *ТУТ МОЗГ*; the rest is under the lid.
   Free space: the back is empty apart from the MagSafe ring guide and title. JLCPCB's silkscreen
   minimum is about 0.15 mm lines and 1 mm tall text; the REV line is 0.9 mm tall, as it was on
   your copy, which JLC normally still prints legibly.
4. Run **Inspect → Design Rules Checker**, and let it refill the zones. Silk over pads only
   gives warnings, and the plot step below trims it off the pads anyway.
5. Make the gerbers in **File → Fabrication Outputs → Gerbers**:
   - Layers: F.Cu, In1.Cu, In2.Cu, B.Cu, F.Paste, B.Paste, F.Silkscreen, B.Silkscreen, F.Mask,
     B.Mask, Edge.Cuts
   - Tick *Use drill/place file origin* and *Subtract soldermask from silkscreen*
   - Click *Plot*
6. Then click *Generate Drill Files*: Excellon, millimetres, *Drill/place file origin*,
   separate PTH and NPTH files, oval holes in alternate mode. Zip the gerber and drill files
   together and upload the zip to JLCPCB.
7. If you also want JLC to assemble it, re-export the placement file with *File → Fabrication
   Outputs → Component Placement*. Artwork doesn't move parts, so the CPL in `jlcpcb/` stays
   valid unless you move a component.

## Importing into EasyEDA

Use **EasyEDA Pro**: EasyEDA Standard doesn't read KiCad 6/7 files. In Pro, import
`magsafe_hifi_dac_easyeda_import.zip` (File → Import → KiCad). It is laid out like KiCad's own
*Archive Project* output: the project files sit at the root of the zip, with every symbol and
footprint library the design uses, and nothing else. The board file carries JLC's
JLC04161H-7628 4-layer stack-up, so EasyEDA's layer manager should list two inner copper layers
holding the ground plane and the 0.9 V pour. Copper pours are included filled, but EasyEDA
rebuilds them on import; check them afterwards. If only the board is needed,
`magsafe_hifi_dac_easyeda_pcb_only.zip` has just the PCB and its footprints. Neither import
is needed to order boards: JLCPCB takes the gerbers zip directly. To open the board in KiCad,
use `magsafe_hifi_dac_kicad.zip` instead: it also carries the 3D models.

## Hand assembly

The XU316 (QFN-60, 0.4 mm pitch, five exposed pads), the CS43131 (QFN-40, 0.4 mm) and, since
rev 2.4, the TPS25751 (WQFN-32, 4 × 4 mm, 0.4 mm), since rev 2.5, the display driver (rev 3.2:
IS31FL3737B, QFN-40, 5 × 5 mm, 0.4 mm), and since rev 3.0 the TLV320ADC3120 (WQFN-20, 3 × 3 mm, 0.4 mm) need
solder paste, not a soldering iron alone. Everything else is 0603 (1.6 × 0.8 mm) or bigger
since rev 3.1, so it can be picked up with ordinary tweezers and nudged straight on the paste;
the paste pulls it square when it melts. The 80 display LEDs are 0603 too: an evening's work,
not a fiddly one. Every LED sits the same way round, cathode towards the top edge of the board
(away from the driver); check the cathode mark on the reel against Lite-On's drawing before
you start. The three status LEDs (rev 3.2) also have their cathodes towards the top edge, next
to U15; the blue one is a XINGLIGHT part, so check its mark against XINGLIGHT's drawing too.

1. Paste the whole board through the stencil (Sn63/Pb37 or SAC305 type 4 paste).
2. Place parts using `docs/magsafe_hifi_dac_assembly_top.pdf`; the designators are there,
   not on the silkscreen. Pin 1 of the XU316 and CS43131 is at the top-left; U14 (TPS25751)
   is turned 180°, so its pin 1 is at the bottom-right. Mind the cathode bands of D1–D4 and the
   corner mark of the LED.
3. Reflow on a hotplate or with hot air: the four-layer board soaks heat, so preheat the
   whole board.
4. Check the QFN edges under magnification and bridge-wick with flux. Before plugging into a
   phone, power it from a current-limited 5 V supply (about 300 mA limit) on the USB-C
   connector and check the rails: 1.8 V, 0.9 V, 3.3 V (USB), 1.8 V (VA), 3.3 V (VP), 1.8 V (clock).
   Feed the 5 V in through a USB-C cable (a USB power meter between a charger and the board
   works well), so the CC lines see a real source. On J1, U14 turns the sink FETs on even with
   no configuration, so VSYS (across C68, one of the two 22 µF capacitors above U14) should read just under 5 V; if it reads
   0 V, look at U14's pins and Q1/Q2 first. Then move the cable to J4: VSYS should be about
   4.6 V through D2, and J1's VBUS pins should stay at 0 V while nothing is plugged into J1.
5. The five switches and the two sealed USB-C sockets have big pads and are easy with an iron if
   you'd rather add them last (the sockets' inner pad row needs paste or a fine tip). Check each
   switch with a meter: its line reads 1.8 V released and 0 V pressed.

## Firmware

`firmware/app_usb_aud_magsafe_dac` is an application for XMOS's `lib_xua` USB Audio
framework, pinned to lib_xua 5.5.0, lib_i2c 6.4.1, lib_i2s 6.0.1 and lib_audio_dsp 1.5.1
(which brings lib_xcore_math 2.4.1), with two files of lib_xua replaced (`firmware/patches/`, see
*Upsampling*). Firmware 3.5, 3.4, 3.3, 3.2 and 3.1 are for the rev 3.2 board (3.1: 3.0 with the IS31FL3737B's
register map; 3.2 to 3.5 add the features below). Firmware 3.4 also carries RNNoise v0.1.1
(BSD licence, `src/extensions/rnnoise/`, with `README_PORT.md` on the few changes). Firmware 3.0 is for
the rev 3.0 and 3.1 boards (same circuit; new key order, the headset ADC; IS31FL3733B). On a
rev 2.4 board, which has no display driver, the display simply stays off
(three red blinks if you try); on 2.x boards no headset ADC answers, so build with `-DMIC_IN=0`
to drop the USB input, and keep firmware 2.6's key order (`pins_to_hid()` in `board_ctrl.xc`).

- USB Audio Class 2.0, asynchronous, 2 channels out, 1 channel in (rev 3.0: the headset's mic).
  No driver needed on iOS, macOS, Android, Linux or Windows 10 and later.
- `src/core/`: board description (`magsafe_dac.xn`), lib_xua settings (`xua_conf.h`: rates
  44.1–384 kHz, 16/24/32-bit, bus powered, USB firmware update, volume in the DAC), and the
  extra tasks and channels lib_xua's `main()` starts (`xua_conf_tasks.h`, `xua_conf_globals.h`).
- `src/extensions/`, by tile:

| File | Tile | Does |
|---|---|---|
| `audiohw.xc` | 1 | CS43131 over I²C, oscillator switching, pop-free amp sequence, plug detect, load measurement, DoP switch-over; the DAC controller task |
| `dac_logic.c` | 1 | the DAC controller's decisions: volume and gain staging, level estimate, safety limits, loudness, filters, personal EQ, upsampling, settings |
| `dsp.c`, `dsp_design.c` | 1 | the audio threads (hub, two EQ cores with the mic clean-up, stereo core with the room simulation, analyser) and their filter design |
| `dsp_ups.c`, `ups_fir.h` | 1 | the upsampler thread and lib_xua's hooks for it; the interpolation filters (`tools/gen_ups_fir.py`) |
| `meas.c` | 1 | the self-measurement sequence (the sine fits run on the analyser core) |
| `board_ctrl.xc` | 0 | the board controller task: buttons, LED, display driver, USB-C PD controller, settings store, console |
| `display.c` | 0 | the display: six modes, the overlays, the idle Game of Life, the driver's register pages |
| `headset.c` | 1 | rev 3.0 headset: 3-pole / 4-pole, the remote's keys (clicks, long press), mic gate, MICBIAS calibration; the TLV320ADC3120's registers are set in `audiohw.xc`, the mic clean-up runs on the left EQ core (`dsp.c`) |
| `buttons.c`, `hostvol.c` | 0 | key state machine; the phone's volume from lib_xua |
| `settings_store.c`, `flash_port.c` | 0 | per-headphone settings in flash, shared safely with USB firmware updates |
| `devcon.c` | 0 | the USB dev console (vendor requests) |
| `conv.c` | 1 | firmware 3.4: the convolution engine (its own thread): partitioned FFT convolution, IR resampling, normalisation, the room tail |
| `dsd2pcm.c` | 1 | firmware 3.5: DSD (DoP) to PCM, in the EQ cores: a 160-tap decimation filter run as byte lookups (`dsd_fir.h`, from `tools/gen_dsd_fir.py`) |
| `dsp_char.c` | 1 | tape, tube and vinyl character (in the EQ cores; the vinyl's stereo part in the stereo core) |
| `aware.c`, `sfx.c`, `beat.c` | 1 | own-voice detection for the awareness (left EQ core), the game sounds (stereo core), the beat tracker (analyser) |
| `ns.c`, `rnnoise/` | 0 | the mic's noise suppressor (its own thread, samples swapped with the left EQ core in an interrupt) |
| `ir_store.c` | 0 | the four impulse-response slots in flash, the upload, streaming the one in use to tile 1 |
| `games.c` | 0 | snake, tetris, pong and the rhythm game |
| `profile.c`, `board.h`, `board_if.h` | both | settings format, options, the interface between the tiles |

### How the XU316 is used

```
tile 0 (8 of 8 cores)                         tile 1 (8 of 8 cores)
  XUD (USB)  endpoint 0 + console   ┌────────▶ audio hub (I²S) ──L, mic──▶ EQ core L ──┐
  endpoint buffer   decouple ───────┘          ▲   │         ──R───────▶ EQ core R ──┼──▶ stereo core ◀──▶ convolution
  MIDI (3.3)   I²C master ◀────────────────────┼─  │ DAC controller        ▲     ▲    │       (rings)       engine (3.4)
  board controller ◀── interface (board_if.h) ──▶┘ │ (volume, safety, ...)  │     └────┘ two frames behind
  noise suppressor (3.4) ◀── one sample each way, every frame, ─────────────┘
                                                    └─▶ upsampler (when on: 2, 4 or 8 frames back per frame)
                                                 analyser (+ beat tracker) ◀── ring buffers ── stereo core, mic
```

The DSP cores are pipelined: each hands on the previous frame's result before computing the
next, so the audio thread never waits for arithmetic. The EQ cores run up to three 8-biquad
cascades per channel on the XU316's vector unit (lib_audio_dsp's cascaded biquads: the static
EQ, then the personal EQ for that ear), plus two slewed loudness shelves; the left one also
cleans up the headset mic. The stereo core runs crossfeed (with the room simulation),
compressor, test generator, average and peak limiters, and the display's meters; the analyser
core measures the A-weighted level and the listening dose, fits the self-measurement's sines, and, for
the display (or on request from the console), ten octave bands on the stream averaged down to
about 48 kHz, as a 20 ms frame and a 1 s reading. Each DSP core times itself every frame. If any needs more than
85 % of a frame at some rate, the firmware switches the DSP off at that rate (bit-exact, LED
two quick red), and the dev console shows the load, so the actual headroom at 384 kHz can be
read off a running board.

### What it does

**Listening**
- **Phone volume in the DAC.** lib_xua answers the phone's volume requests but no longer
  scales the samples (`XUA_OUT_VOLUME_IN_MIXER`); the firmware sends the volume to the CS43131
  (0.5 dB steps, after its own DSP). So DSD over DoP plays at any volume, and the DSP never
  loses resolution to the volume control. Whatever headroom the EQ takes (its pre-gain), the
  DAC gives back as long as the phone isn't at full volume; the dev console shows any part it
  couldn't give back.
- **DSD to PCM** (firmware 3.5, on by default). Each EQ core turns its channel's DoP words into
  PCM at the stream rate (DSD64 → 176.4 kHz, DSD128 → 352.8 kHz) before its EQ, so DSD gets the
  same processing and the same safety features as PCM, and the display and dose meter see it.
  The filter is a 160-tap linear-phase low-pass at the DSD bit rate, decimating by 16: flat to
  20 kHz within 0.002 dB at DSD64, 117 dB down from 156.4 kHz (everything that would fold into the
  audio band); 100 % modulation is 0 dBFS, so SACD's 0 dB level is −6 dBFS. The DAC stays in PCM
  mode; the change is a 16-frame mute and the usual 256-frame fade in. A word without DoP markers
  counts as DSD silence, so a stream that stops being DoP can't turn into noise. Off
  (`dsd_pcm 0`, the control page or the app), the DAC decodes DSD itself, bit-perfect, with no DSP,
  as in 3.4. The LED is magenta for DSD either way.
- **EQ at every rate.** Five presets (flat, warm, bass, vocal, smooth) and a **custom** slot
  with up to **ten** bands plus pre-amp (3.1 and older: six), loaded from an AutoEQ
  `ParametricEQ.txt` with the control page or the dev console. Up to 384 kHz (with the personal
  EQ as well, 384 kHz may be more than the cores manage: the load guard then makes it bit-exact).
- **Personal EQ from a hearing test** (firmware 3.2). The control page plays short beep bursts
  (three 200 ms beeps) in one ear at 250 Hz – 8 kHz and finds the quietest you hear, by the
  usual audiometry steps (down 10 dB after a yes, up 5 dB after a no, the threshold is the
  lowest level heard twice going up). Your thresholds, less the normal shape of hearing (ISO 226)
  and less your best point, become eight peaking bands per ear (0 to +12 dB, by default half the
  difference). The largest boost comes off the digital level and the DAC gives it back. It is
  not a medical test: it measures how you hear through these headphones, which is exactly what
  an EQ can correct. The beeps never go above about 85 dB SPL by the DAC's own estimate.
- **Crossfeed, three kinds.** bs2b (as before), a **head model** (the Brown–Duda spherical head
  with speakers at ±30°, so each ear hears the other channel 261 µs later, shadowed by the head),
  or **speakers in a room** (firmware 3.2): the head model for the direct sound plus the 24
  first-order reflections of a 4.7 × 5.7 × 2.7 m room (image sources; each has its own delay to
  each ear, 1/distance and a wall absorption, and the ones that reach an ear round the head go
  through the head-shadow filter; band-limited to 120 Hz – 7 kHz) and a four-line feedback delay
  network for a 0.35 s reverb tail. Up to 96 kHz; above that it falls back to the head model.
- **Upsampling** (firmware 3.2, off by default, `set upsample 1` or the control page). The DAC
  runs at 352.8 kHz (44.1 kHz family) or 384 kHz (48 kHz family) from any lower stream rate:
  ×8, ×4 or ×2 on a dedicated core, with a linear-phase filter of 96 taps per phase (flat within
  0.00001 dB to 0.4535 fs, 135 dB down from 0.5465 fs, about 1 ms of extra latency; the original
  samples pass unchanged). The CS43131's own filters then work above the audio band. DoP and the
  self-measurement always run at the stream rate (a short mute while it switches). Switching
  restarts the I²S link: about 50 ms of silence.
- **Loudness.** Bass lifts as the volume goes down (0.4 dB per dB below a music level of
  83 dB SPL, up to 12 dB; treble a third of that), so quiet listening doesn't go thin.
- **Commute compressor.** A gentle stereo compressor (3:1 above −30 dBFS RMS, 6 dB make-up in
  the DAC) for trains and planes, where quiet passages vanish under the noise.
- **DAC filters.** The CS43131's own interpolation filters: fast or slow roll-off, linear or
  minimum phase, or non-oversampling. Default: fast minimum phase, the same as before.
- **Balance, mono, channel swap, polarity** (dev console). Balance, swap and polarity are done
  in the DAC, so they stay bit-exact.

**Headphones**
- **Settings per headphone.** At every plug-in the DAC measures the load's DC resistance; the
  firmware recalls the settings last used with that resistance (within 1 Ω or 4 %), or starts a
  new set from the defaults. Eight are kept in flash, the least recently used replaced first.
  Two IEMs with the same resistance share one set. The LED blinks green twice for a recalled
  pair, white once for a new one.
- **Pause on unplug**, **output range from the load** and **idle power-down** as in 2.4.

**Hearing safety** (estimates: SPL = headphone sensitivity + output voltage)
- The sensitivity comes from the dev console (`set sens 118`, dB SPL per Vrms, remembered per
  headphone) or is assumed from the load: 115 dB/V up to 50 Ω, 105 up to 120 Ω, 100 above.
- **Peak limiter**, on by default at 110 dB SPL (the level of a sine whose peak it lets
  through). While full scale stays under the limit at the current volume, it isn't even in the
  signal path.
- **Average limiter** (off by default): holds the average level to 85 dB SPL, with slow
  attack and release.
- **Listening dose.** The analyser integrates the A-weighted sound exposure against the WHO
  safe-listening allowance of 80 dB(A) for 40 hours a week. It is kept in flash; at 100 % the LED
  blinks red every 8 s. The board has no clock, so it can't tell when a week has passed: reset
  the count yourself (hold PLAY 10 s, or `dose-reset`).

**Display (rev 2.5 board on)**
- **Spectrum:** ten octave bands, 31.5 Hz to 16 kHz, measured on what goes to the DAC (after the
  EQ, before the DAC's volume, so the display doesn't change with the phone's volume), 50 times a
  second. A band lights its first LED at −41 dBFS and the red one at −6 dBFS, 5 dB a step. Bars
  jump up and fall one LED every 60 ms; a peak dot holds 0.7 s. In silence, and during native DSD (DSD to PCM off), it is dark.
- **Firmware 3.2 modes** (hold NEXT + PREV for 0.5–5 s to step through them; a column flashes
  to say which): **VU meter** (left on rows 2–4, right on rows 7–9; 0 VU = −18 dBFS, red at +3 VU),
  **peak meter** (−40 … −0.1 dBFS, falls 20 dB in 1.5 s, a hold dot), **spectrogram** (the
  bands scrolling in from the red edge, one column every 100 ms), **beat** (ripples, bars or
  sparks on the bass beats) and **Game of Life**.
- **Overlays** over any mode: a volume bar when the phone's volume changes, the EQ curve when the
  preset changes (2 dB per LED from the middle), a battery when charging the phone starts, and
  the red column when a sample clips. Each can be switched off.
- **Idle:** 10 s after the music stops the Game of Life runs for 5 minutes, then the display
  goes dark until music comes back (`set disp_idle 0` keeps it dark).
- Hold NEXT + PREV together for 5 s to switch it on or off. A short wipe across the bars says it
  is on. Every display setting is kept in flash.
- Dev console: `set display 1`, `set disp_mode 0-5`, `set disp_overlay 15`, `set disp_idle 1`,
  `set disp_bright 1-8` (default 5), `set disp_top -12` (red LED level, dBFS), `set disp_step 3`
  (dB per LED), `set disp_peak 0`.
- Power: at the default brightness about 0.5 mA per lit LED from the phone, so typically
  10–20 mA, at most 40 mA with every LED lit. Off, the driver sleeps at about 3 µA.

**Headset (rev 3.0 / 3.1 board)**
- **Mic for calls.** A 4-pole (CTIA) headset's mic goes to the phone as a one-channel USB
  input, so calls and voice memos use it. 24 dB of analogue gain by default (`set mic_gain`,
  0–42 dB, kept in flash), muted while a remote key is down and for 150 ms after, so the clicks
  don't reach the call. With a 3-pole plug, or `set mic 0`, the phone gets silence.
- **Call clean-up** (firmware 3.2, each part on by default and switchable): a **100 Hz
  high-pass** (rumble, handling, wind), a gentle **noise gate** (15 dB down between words; it
  learns the room's noise floor from the quietest moments of the last 1.5 s, so it follows you
  from a quiet room to a train) and an **automatic level** that holds speech near −20 dBFS
  (`set mic_target`, −30 … −10), from −6 to +15 dB, coming down fast and going up slowly, and
  holding its gain while you're silent. It runs on the left EQ core at the stream rate.
  Video-call apps add their own processing on top; if a call sounds pumped, switch off the
  gate or the level here (`set mic_gate 0`, `set mic_agc 0`).
- **Remote keys**, Android / CTIA style: play/pause (one click), next (two), previous (three),
  voice assistant (hold 0.7 s, or the assistant key), vol+ and vol− (held as long as pressed).
  They go out as the same USB media keys as the board's own. Apple's single-button headsets
  work for play/pause and the clicks; Apple's volume keys signal in a way this doesn't read.
- **Self-calibrating.** With the jack empty the ADC's MICBIAS is switched between 2.75 and
  3.01 V for half a second and the remote's sense channel is calibrated from the two levels, so
  the key thresholds don't depend on part tolerances.
- The assistant key is HID *Voice Command* (Android's assistant); iOS may ignore it.

**Self-measurement through a loopback plug** (firmware 3.2)
- A 4-pole plug wired back into the headset mic input measures the board's own analogue path:
  tip (L) and ring 1 (R) each through **10 µF + 10 kΩ** to the sleeve (mic), and **4.7 kΩ** from the
  sleeve to ring 2 (ground), which makes the jack see a headset mic. That is about −20 dB into
  the mic input. Electrolytics with + towards the sleeve (it sits at about 1.8 V), or film.
- Start it from the control page or `magsafe_ctl.py measure`. The board sets the mic gain for
  −12 dBFS at the ADC, then plays 31 sine steps from 20 Hz to 20 kHz in each channel and fits
  each recorded one (a three-parameter sine fit on the analyser core): frequency response
  relative to 1 kHz, THD+N at every step, the noise floor and the channel balance. About
  25 seconds. While it runs every DSP stage, the balance and the swap / polarity are off and the
  DAC runs at the stream rate; everything comes back afterwards.
- It measures DAC + headphone amplifier + mic input together. The mic input's coupling capacitor
  (C80 with the ADC's 10 kΩ, about 14 Hz) takes about 2 dB off at 20 Hz (the page can take it
  out), and the ADC's own noise and distortion set the floor: THD+N near −90 dB means the
  analogue path is as good as this method can see. Use a 44.1 or 48 kHz stream (THD+N counts
  everything up to half the sample rate).

**The control page** (firmware 3.2, `firmware/tools/webusb/index.html`)
- One HTML file, no install: every setting, the custom EQ with a response plot and AutoEQ
  import, the hearing test and personal EQ, the measurement with plots, the display, the mic,
  the generator and live telemetry. It talks to the board over WebUSB, so it needs **Chrome or
  Edge** (Windows, macOS, Linux, ChromeOS or **Android**: plug the DAC into the phone and set it
  up there). Safari and iOS have no WebUSB.
- WebUSB pages must come from `https://` or `localhost`: put the file on any HTTPS host (GitHub
  Pages works), or on a computer run `python3 -m http.server` in `firmware/tools/webusb` and open
  `http://localhost:8000`. Chrome on a computer usually opens it straight from the file too.
- It uses the same vendor requests as the dev console. Linux needs the udev rule below; Windows
  uses the WinUSB binding lib_xua's descriptors give the DFU interface (the page claims that
  interface; untested on Windows so far).
- Optional: build with `-DWEBUSB_LANDING_URL=\"you.github.io/dac\"` (your page's address without
  `https://`) and Chrome offers to open the page whenever the DAC is plugged in (a WebUSB platform
  descriptor added to lib_xua's BOS descriptor, alongside its Microsoft OS 2.0 one).

**The iPhone app** (firmware 3.3, `firmware/tools/ios`, *DAC Control*)
- Everything the control page does, on an iPhone (iOS 16 or later): status, sound settings, the
  custom EQ with AutoEQ import (paste it or pick the file), the hearing test and personal EQ, the
  measurement with its plots, display, mic, generator, housekeeping.
- iPhone apps can't send USB vendor requests, so firmware 3.3 adds a class-compliant **USB MIDI
  port** (one in, one out, no driver anywhere) and the console's requests travel over it as SysEx:
  `F0 7D 4D 53 …` (7D is MIDI's manufacturer ID for non-commercial use), one reply per request
  (`src/extensions/midi_sysex.h` has the format). The MIDI thread runs on tile 0 next to
  endpoint 0 and hands each request to the same `devcon_handle()`, with its own command queue.
  Music keeps playing from any app meanwhile. Build with `-DMIDI_CONTROL=0` to leave the port out.
- **No Mac needed:** put the `firmware/tools/ios` folder in a GitHub repository and GitHub's Macs
  build it (`.github/workflows/build-ios.yml`: XcodeGen, then an unsigned `xcodebuild`); download
  the `.ipa` from the run and install it from Windows with **Sideloadly** and your Apple ID (a free
  one re-signs every 7 days). Step by step: `firmware/tools/ios/README.md`.
- The DAC also shows up as a MIDI device on computers ("MagSafe Hi-Fi DAC"); it ignores anything
  but its own SysEx, and answers MIDI's universal identity request.

**Character** (firmware 3.4)
- **Tape**: soft symmetric saturation behind a treble pre-emphasis (and the de-emphasis after it),
  the low "head bump", a top end that softens as the drive goes up, wow (0.9 Hz), flutter (6.3 Hz),
  a slow random drift, and hiss. **Tube**: asymmetric saturation (the second harmonic first, as a
  single-ended stage), a touch of low warmth, the output transformer's top end. **Vinyl**: mild
  saturation, a softer top, wow at 33⅓ rpm and warp, surface noise, rumble, crackle and pops, and the
  cartridge's crosstalk with the bass narrowed towards mono.
- Drive, noise and wow from 0 to 100 (control page, app, `magsafe_ctl.py char tape 60 30 40`).
  Small signals keep their level whatever the drive; the saturator is 2× oversampled up to 96 kHz;
  the modulation and the clicks are the same in both channels, so the image stays put. Runs in
  the EQ cores (float), up to 192 kHz.

**Convolution** (firmware 3.4)
- Its own thread on the DSP tile: uniform partitioned FFT convolution (256-sample blocks,
  512-point FFTs on lib_xcore_math, 96 KB of spectra). An **EQ** (left, right) gets 3072 taps per
  ear, a **symmetric room** (ipsilateral, contralateral) 3072, a **four-path room** (LL, LR, RL, RR)
  2048: 64 / 43 ms at 48 kHz. Up to 96 kHz; 16 ms of latency (at 48 kHz).
- **Rooms** (binaural room impulse responses, from a WAV) take the place of the speakers
  simulation. Past the IR's end a small reverb network carries the tail on, matched to the IR's
  own decay (low and high frequencies separately) and level, so a 64 ms IR of a 0.5 s room still
  sounds like that room.
- **Headphone correction** from AutoEQ: ParametricEQ.txt (any number of filters: no ten-band
  limit), GraphicEQ.txt or its results CSV become a 48 kHz FIR filter on the computer or the phone,
  minimum phase (2048 taps, no delay) or linear phase (1535 taps, 16 ms). The control page, the app
  and `magsafe_ctl.py` design exactly the same filter (the tests check it to 1e-9).
- One upload serves every rate: the IR is kept in flash at its own rate (four slots, 68 KB each) and
  the DAC resamples it (windowed sinc, flat to 0.88 × the lower Nyquist, images and aliases
  90 dB down) whenever the stream rate changes. It is scaled so the loudest frequency sits 1 dB
  under full scale, and the DAC volume gives the difference back as it does the EQ's pre-gain.
- If a block isn't ready in time it plays dry; two bad seconds in a row and the engine steps out
  until the next load (the console shows its load and late blocks).

**Calls** (firmware 3.4)
- **Noise suppression**: RNNoise (v0.1.1, its 87k-weight network) cleans the headset mic while an
  app records it, at 44.1 or 48 kHz, in place of the noise gate (30 ms more delay). It runs on tile
  0's last free core; the left EQ core swaps one sample each way with it every frame (an interrupt
  on tile 0, so nothing waits). If it ever falls behind it gives up until the next call and the
  gate comes back. Same output as upstream RNNoise, bit for bit (host test).
- **Conversation awareness**: the music goes down (6–30 dB, 15 by default) while you talk into the
  headset mic. It listens in the speech band against the room's noise floor and learns how much of
  the music leaks from the earpieces into the mic, so the music itself doesn't set it off; it holds
  for 1.2 s after you stop. Mode 2 also plays what the mic hears while the music is down (the
  room, at −20 … +12 dB). Off by default.
- **Sidetone**: your own voice in the headphones during calls, straight from the mic (no delay),
  −40 … −6 dB, −24 by default.

**Games** (firmware 3.4, on the display)
- **VOL+ and VOL− held together for 2 s** opens the menu (and leaves it again); VOL+ and VOL− now
  wait 100 ms before they go to the phone, as NEXT and PREV do, so the pair never changes the volume.
  While the menu or a game is up the board's keys play it (VOL+ up, VOL− down, PREV left, NEXT right,
  PLAY the action) and the music keeps playing; the headset remote still controls the phone.
- **Snake**, **Tetris** (8 wide, 10 tall), **Pong** against the DAC (first to 5) and **Rhythm**: notes
  fall in three lanes (PREV, PLAY, NEXT) to the beat the analyser hears in your music (a beat tracker
  on the onsets of the kick and the hi-hats, 62–188 BPM), or to its own metronome when there's no
  clear beat. Best scores are kept in flash. Sounds come from the stereo core, at −24 dBFS by default.
- If the display reads mirrored in your case, build with `-DGAME_MIRROR=1`.

**Experimental (dev unit)**
- **USB dev console** (`firmware/tools/magsafe_ctl.py`, pyusb): status of everything below,
  every parameter, AutoEQ import, the generator, the personal EQ, the measurement.
- **Test generator** in the stereo core: sine, pink, white, a left/right identification
  sequence, polarity pulses, a 20 Hz–20 kHz sweep and the hearing test's bursts, at a set level
  and channel, after the EQ and before the safety limiter. For measuring the board with an audio
  analyser, or checking a cable. While it runs the amplifier stays on even if the phone sends
  silence.
- **Meters:** effective bit depth of the incoming stream (a 16-bit file reading 16 means the
  phone sends it bit-perfect), the audio oscillator's offset from the XMOS crystal in ppm,
  per-core DSP load, output peaks and clips, limiter gain reduction, A-weighted SPL, dose and
  the octave-band analyser.
- **xSCOPE probes** (`-DXSCOPE_PROBES=1`): output samples and limiter gain streamed live over
  the XTAG (`config.xscope`).
- **USB loopback input** (`-DLOOPBACK_IN=1`): a 2-channel USB input carrying exactly what goes
  to the DAC, to record and check the processing on a computer. It replaces the mic input.

**Upsampling and lib_xua.** lib_xua runs the DAC link at the USB rate, and its only rate
converter is a fixed ×3 for voice, so firmware 3.2 replaces one file of lib_xua 5.5.0, its audio
hub (`firmware/patches/lib_xua_5.5.0/`, every change marked `MSDAC`, also as a diff): the I²S
side can run 2, 4 or 8 times faster than the stream, the board picks the ratio before every
clock set-up, and it can ask for a restart between two sample transfers. Firmware 3.3 replaces a
second one, `usb_midi.xc` (lib_xua's MIDI UART task), with a call to the board's MIDI thread.
`CMakeLists.txt` copies both over the fetched library at configure time and stops if lib_xua
isn't 5.5.0.

### Buttons

| Buttons | Does |
|---|---|
| tap PLAY | Play/Pause (sent on release) |
| VOL+ / VOL− / NEXT / PREV | as labelled (phone media keys); they go out 100 ms after the press |
| hold NEXT + PREV 5 s | display on / off (rev 2.5 board) |
| hold NEXT + PREV 0.5–5 s, let go | next display mode (firmware 3.2) |
| hold VOL+ + VOL− 2 s | the game menu, or leave it (firmware 3.4; then the keys play the game) |
| hold PLAY, then VOL+ / VOL− | DAC trim up / down 1 dB |
| hold PLAY, then NEXT / PREV | next / previous EQ preset (custom only once it has bands) |
| hold PLAY, let go after 1 s | crossfeed: off → bs2b → head model → speakers → off |
| … after 2.5 s | loudness on / off |
| … after 5 s | commute compressor on / off |
| … after 10 s | reset the listening dose |

A headset remote sends plain media keys (see *Headset* above); the board's PLAY combinations are
on the board's keys only.

While PLAY is held, the LED blinks cyan at 1 s, yellow at 2.5 s, magenta at 5 s and white at
10 s, so you can tell what letting go will do. Two keys squeezed together, or PLAY and another
key within 250 ms, do nothing until all are released. NEXT, PREV, VOL+ and VOL− wait 100 ms before
they go to the phone, so pressing a pair for the display or the games never skips a track or changes
the volume first.

### LED

| LED | Means |
|---|---|
| green / blue / magenta | playing up to 48 kHz / hi-res PCM / DSD (DoP) |
| cyan | test generator running |
| off | idle or no plug |
| yellow blip every 4 s | charging the phone through J4 |
| red blip every 8 s | the week's listening dose is used up |
| 1 / 2 / 3 cyan at plug-in | output range chosen: 1 / 1.41 / 1.73 V |
| two green / one white after that | headphone recognised / new headphone |
| n white (one red = flat) | EQ preset n (the custom slot is 5) |
| two / three / four cyan, one red | crossfeed bs2b / head model / speakers, off |
| two blue / three green / three red | measurement started / done / failed |
| two yellow / one red | loudness on / off |
| two magenta / one red | compressor on / off |
| long white | dose reset |
| short white (red at the limit) | trim step |
| two quick red | the DSP couldn't keep up at this rate and switched off |
| two long red at power-up | no flash data partition: settings are not saved (see below) |
| three red at power-up | no TPS25751 configuration compiled in: plays fine, can't charge the phone |
| five red at power-up | configuration load failed |
| one red after NEXT + PREV | spectrum display off (on: the display wipes across instead) |
| three quick red after NEXT + PREV | no display driver answering (a rev 2.4 board, or U16 not soldered) |
| three quick green / one white | game menu opened / left (firmware 3.4) |

### Dev console

```sh
pip install pyusb                         # and libusb (macOS: brew install libusb)
python3 firmware/tools/magsafe_ctl.py status
python3 firmware/tools/magsafe_ctl.py set sens 118          # your IEMs' sensitivity, dB SPL / Vrms
python3 firmware/tools/magsafe_ctl.py eq-import "Truthear Zero ParametricEQ.txt"
python3 firmware/tools/magsafe_ctl.py gen sine 1000 -20     # 1 kHz at -20 dBFS, both channels
python3 firmware/tools/magsafe_ctl.py set display 1         # rev 2.5: spectrum display on
python3 firmware/tools/magsafe_ctl.py set mic_gain 30       # rev 3.0: headset mic gain, dB
python3 firmware/tools/magsafe_ctl.py set upsample 1        # DAC at 352.8 / 384 kHz
python3 firmware/tools/magsafe_ctl.py measure               # loopback plug in: measure the board
python3 firmware/tools/magsafe_ctl.py pers-show             # the personal EQ the hearing test made
python3 firmware/tools/magsafe_ctl.py params                # everything "set" knows
python3 firmware/tools/magsafe_ctl.py char vinyl 30 50 40   # 3.4: vinyl, drive 30, noise 50, wow 40
python3 firmware/tools/magsafe_ctl.py ir-autoeq 0 "Truthear Zero ParametricEQ.txt"   # needs numpy
python3 firmware/tools/magsafe_ctl.py ir-wav 1 studio_brir.wav room   # a two-channel symmetric room
python3 firmware/tools/magsafe_ctl.py ir-list               # the slots; ir-select 0 / off
python3 firmware/tools/magsafe_ctl.py aware duck 15         # music 15 dB down while you talk
python3 firmware/tools/magsafe_ctl.py game rhythm
```

On Linux, let your user reach the board without sudo (for the console and the control page):

```sh
echo 'SUBSYSTEM=="usb", ATTR{idVendor}=="20b1", ATTR{idProduct}=="0016", MODE="0666"' | sudo tee /etc/udev/rules.d/70-magsafe-dac.rules
sudo udevadm control --reload-rules   # then replug the DAC
```

The console uses USB vendor requests on endpoint 0, which macOS and Linux allow without a
driver. On Windows, libusb needs a WinUSB binding (lib_xua's MS OS descriptors give one to the
DFU interface; untested). Phones don't offer this, so it is a computer-side tool; the settings
it makes are saved with the headphone's profile and stay on the board. For a phone, use the
control page in Chrome on Android.

### Options

In `src/extensions/board.h`, all overridable with `-D` on the build line: defaults for every
setting (`EQ_DEFAULT_PRESET`, `XFEED_DEFAULT`, `LOUDNESS_DEFAULT`, `TRIM_*`,
`DAC_FILTER_DEFAULT`, `DAC_HPF_ENABLE`, `SAFETY_*`, `SENS_*_DBV`), `DSP_MAX_FS` (384000) and
`DSP_LOAD_LIMIT_PCT` (85), `IDLE_TIMEOUT_S`, `HP_DETECT_INVERT`, `PAUSE_ON_UNPLUG`,
`AUTO_GAIN`, `VOLUME_IN_DAC`, the rev 3.0 headset's `MIC_IN`, `MIC_GAIN_DEFAULT_DB` and
`REMOTE_DEFAULT`, firmware 3.2's `UPSAMPLE_DEFAULT` (0), `BINAURAL_MAX_FS` (96000),
`MIC_HPF_DEFAULT`, `MIC_GATE_DEFAULT`, `MIC_AGC_DEFAULT` (1) and `WEBUSB_LANDING_URL` (unset),
firmware 3.4's `CONV_MAX_FS` (96000), `CONV_ARENA_KB` (96: the convolution engine's spectra; 64
gives 2048 / 1280 taps and 32 KB back), `CHAR_MAX_FS` (192000), `NS_ENABLE` (1: 0 builds without
the noise suppressor, its thread and RNNoise), `NS_DEFAULT` (1), `AWARE_DEFAULT`
(0), `DUCK_DB_DEFAULT` (15), `TALK_DB_DEFAULT` (0), `SIDETONE_DEFAULT` (−24), `SFX_DB_DEFAULT` (−24)
and `GAME_MIRROR` (0), firmware 3.5's `DSD_PCM_DEFAULT` (1) and `DSD_PCM_MAX_FS` (352800; 176400
converts DSD64 only and leaves DSD128 native), and the experimental `DEVCON_ENABLE`, `XSCOPE_PROBES`, `LOOPBACK_IN`.

### Saved settings and the flash

Settings live in the flash's data partition: the eight headphone profiles, the custom EQ, the
personal EQ, the options (upsampling, DSD to PCM, mic clean-up, display), the dose and a boot counter, 252
bytes written to a fresh 256-byte page five seconds after a
change (the dose alone at most every ten minutes), in a ring of four 4 KB sectors. A write lost
to a power cut costs one page; the previous copy is still there. USB firmware updates and
settings writes take turns on the flash (a lock in `flash_port.c`). Firmware 3.2 reads the
settings 3.1 and older saved (version 1, six bands) and rewrites them in its own format.
Firmware 3.4 keeps its newer settings (character, noise suppression, awareness, sidetone, game
sounds, the IR in use, the games' best scores) in a second, 64-byte image in its own ring (sectors
5–6), written the same way, and the four impulse responses from sector 16 on (17 sectors each:
a header page, then the 16-bit taps). An upload erases each sector just before writing it and writes
the header last, after reading the data back against its CRC, so a slot is complete or empty.

The data partition only exists if `xflash` is told to leave one: flash with
`--boot-partition-size 0x200000` (below), which keeps 2 MB for the factory and upgrade images and
gives the other 2 MB to data. Without it the board works but forgets settings at power-off, and
the LED blinks red twice at power-up.

### The TPS25751 configuration (once, for charge-through)

1. Open TI's *TPS25751 Application Customization Tool* (free, on ti.com) and set it up as
   listed in `firmware/docs/tps25751_config.md`: dual-role power, sink at attach, UFP data
   role, PR_Swap allowed, source 5 V / 1.5 A, sink 5 V / 0.9 A, GPIO1 as the charger-present
   input.
2. Export the **patch bundle for I²C host loading** as a .bin file.
3. `python3 firmware/tools/bin2h.py path/to/the.bin` writes
   `src/extensions/tps25751_patch.h`. Rebuild and flash.

Without it, everything except charge-through works, and the LED flashes red three times at
power-up as a reminder.

### Building, flashing, testing

Build and flash with the XMOS XTC tools (15.3 or later) and an XTAG-4 on J3:

```sh
cd firmware/app_usb_aud_magsafe_dac
cmake -G "Unix Makefiles" -B build      # first run fetches lib_xua, lib_audio_dsp and friends,
                                        # then puts firmware/patches' audio hub into lib_xua
xmake -C build
xflash --boot-partition-size 0x200000 --factory bin/app_usb_aud_magsafe_dac.xe   # first time, XTAG
```

After that, updates can go over USB with XMOS's `xmosdfu` tool; the settings survive them.

The C parts (DSP pipeline, DAC policy, settings store, buttons, console, profiles) have host
tests that run on a PC with gcc: `firmware/test/run_tests.sh`. They run the real DSP code
on pthreads, with lib_audio_dsp's own filter design and C models of its assembly routines,
and check things like the bit-exact path, EQ curves, giveback, crossfeed delay, limiter
ceiling, DoP pass-through, generator, level estimate, flash recovery, (3.0) the headset
remote, 3-pole detection, calibration and mic path, and (3.2) ten-band and personal EQ, the
room simulation's reflections and decay, the hearing-test bursts, the mic clean-up, the display
modes and overlays, the settings migration, the upsampler (its error is 120 dB below the signal
and its images 125 dB down, run through the same calls the patched hub makes) and a complete
self-measurement through a simulated loopback plug, and (3.3) the console over MIDI SysEx: event
packets in every form a host may use, the longest replies, malformed and foreign messages, the
two command queues, the identity reply and a host that stops reading, and (3.4) the convolution
engine against a direct convolution (every kind, the path routing, the resampler's flatness and
images, the room tail's decay and level, late blocks, overload, a stall, rate changes), the
character effects (unity small-signal gain, the harmonics, oversampling, wow, crackle in both
channels), the IR upload through the console into the flash (CRC, order, short, bad headers,
deleting the slot in use, a power cycle), the settings' second ring, the beat tracker, the
own-voice detector against music leaking into the mic, the noise suppressor's sample exchange
and its give-up, every game played by a bot, and through the whole pipeline: character, an IR
built at the stream rate with its giveback, a room replacing the speakers simulation, ducking,
talk-through, sidetone, the game sounds, and RNNoise in the mic path, and (3.5) the DSD-to-PCM
converter against the filter written out in double precision, its DC, level and delay on a
sigma-delta-modulated sine, DSD silence and non-DoP words, and through the pipeline: the DAC left in
PCM mode, the mute while the filter fills, the DSP on converted DSD, upsampling, and back to PCM
(352 checks, plus RNNoise
against upstream v0.1.1, bit for bit). The iPhone app's own logic has tests too
(`firmware/tools/ios/test_core.sh`, 61 checks, run by every cloud build): its SysEx and UMP
packing, decoding, EQ maths, the hearing test and the IR designer (against the Python one), with
round trips through a stand-in DAC built from the firmware's own `midi_sysex.c` and `devcon.c`.

**What hasn't been tried on hardware yet:** firmware 3.2 has been checked with the host tests
only. It has not been built with the XMOS tools here, so expect a round of compiler fixes on
the first `xmake`, above all in the XC files (`audiohw.xc`, `board_ctrl.xc`) and the patched
audio hub. Things only the board can show: whether the hub keeps I²S timing at 384 kHz with the
upsampler's hooks, the cores' real load (read it off the control page's DSP card), and the
WebUSB page on Windows. Firmware 3.3 adds two XC files to that list (`board_midi.xc` and the
replaced `usb_midi.xc`) and a seventh thread on tile 0 (if the build runs out of channel ends,
`-DMIDI_CONTROL=0` takes the MIDI port out again). The iPhone app has only been compiled here
against stand-ins for Apple's frameworks; your first GitHub run is its first real build, so it
may need a fix or two (send me the `error:` lines).
Firmware 3.4 fills both tiles (8 threads each) and has the most to prove on the chip:
- **Memory.** The convolution engine takes about 140 KB of tile 1 (its 96 KB of spectra, the rings,
  the tail), RNNoise about 130 KB of tile 0 (its weights and state). The first build's memory report
  says whether it fits; if tile 1 is short, `-DCONV_ARENA_KB=64` gives 32 KB back.
- **Speed.** RNNoise needs roughly 25 million operations a second; a core gets 75 MIPS with all
  eight running, so it should fit, but only the chip can say (the Calls card shows its load; it
  steps aside by itself if it falls behind). The convolution engine's load at 96 kHz with a room
  is the other one to watch (Effects card: load and late blocks). XUD with 8 threads on tile 0 is a
  configuration XMOS allows on xcore.ai, but worth a long listening test.
- **The XC** in `board_ctrl.xc`, `audiohw.xc` and the interrupt code in `ns.c` (lib_xcore's
  interrupt macros) has only been read, not compiled.
- **The way out** if tile 0 is the problem (out of memory, threads or channel ends, or `ns.c`
  won't compile): `-DEXTRA_BUILD_FLAGS="-DNS_ENABLE=0"` leaves the noise suppressor out entirely
  (its thread, RNNoise, about 130 KB); everything else in 3.4 stays, and calls keep the noise gate.
  Send me the message either way.

Firmware 3.5's DSD to PCM adds about 10 KB to tile 1 (its tables) and about 100 instructions per
frame to each EQ core while DSD plays. At DSD64 (176.4 kHz) a core has about 425 instructions a
frame; at DSD128 (352.8 kHz) only about 210, shared with the EQ, so DSD128 with the EQ on may trip
the overload guard (the DSP then switches off, the conversion keeps going) or, worse, crackle. If it
does, `-DDSD_PCM_MAX_FS=176400` leaves DSD128 native. The converted level against the DAC's own DSD
decoder has not been compared on a board.

## Check before you order

These are the points I could not settle from here.

1. **CS43131 support parts.** Filter, charge-pump and decoupling values follow Cirrus's
   typical-connection figure and two working XU316 + CS43131 designs. Check them against
   [Cirrus DS1155](https://statics.cirrus.com/pubs/proDatasheet/CS43131_DS1155F2.pdf),
   including the exposed-pad land size of the QFN-40.
2. **Oscillators.** X1 and X2 run from 1.8 V and pin 1 switches their output, so a substitute
   must be rated for 1.8 V and have an output-enable (tri-state) or standby pin 1. The SCTF SX2M
   parts (rev 3.2) are 1.62–3.63 V output-enable parts (the *TNN* suffix); LCSC's listing gives
   no phase-noise figure. They sit on KiCad's Seiko Epson SG-210 2.5 × 2.0 mm pattern, like the
   Kyocera parts did: hold SCTF's land drawing and pin 1 description against it once. The Kyocera KC2520Z24.5760C15XXK and KC2520K22.5792C1GE00 of rev 3.1 (DigiKey) fit
   the same pads and stop the idle oscillator altogether, if you'd rather buy those two.
3. **Flash QE bit.** The XU316 boots in quad SPI mode. Winbond ships the W25Q32JW-IQ with
   quad mode enabled; if a different variant is fitted, set the QE bit once before flashing.
4. **xSYS2 header pinout.** Fixed in rev 2.3 to the XTAG 4 table (see *Board*). Line up pin 1
   (marked on the assembly drawing) with pin 1 of the XTAG's ribbon cable.
5. **USB impedance.** Confirm the 0.25/0.15 mm pair with JLCPCB's impedance calculator for
   the stack-up you pick.
6. **Firmware not compiled here.** The XMOS tools need an account login, so the firmware was
   written against the lib_xua 5.5.0, lib_audio_dsp 1.5.1, lib_dfu and lib_xud sources and a
   hardware-tested XU316 + CS43131 driver, but not built for the XU316. Expect to fix compile
   errors on the first build, most likely in the XC files (`audiohw.xc`, `board_ctrl.xc`: the
   new tile-to-tile interface) and in the task wiring (`xua_conf_tasks.h`). The C files all
   compile with gcc and pass the host tests (`firmware/test`), but on a PC the XMOS-specific
   parts (lib_audio_dsp's assembly, channels, timers, the flash library, USB) are stand-ins.
   Firmware 2.5 is about three times the board code of 2.4; 2.6 adds the display (`display.c`,
   the IS31FL3733B set-up in `board_ctrl.xc`, a new `get_bands` call on the tile interface);
   3.0 adds the headset (`headset.c`, the ADC driver in `audiohw.xc`, lib_xua's I²S input on
   X1D34 with `I2S_CHANS_ADC 2` and one USB input channel, a sixth HID usage); 3.1 changes only
   the display driver's register map (`display.c`, for the IS31FL3737B) and names. Firmware 3.0
   is the one for rev 2.5–3.1 boards (IS31FL3733B).
   - Tile 1 runs 6 threads plus a start-up branch, 7 of 8. If the build adds one more there,
     the analyser core is the one to fold into the stereo core.
   - The DSP's real load is unknown until it runs: 2.5 measures it and switches the DSP off
     at any rate where a core runs over (`magsafe_ctl.py status` shows the percentages).
   - `XUA_OUT_VOLUME_IN_MIXER` without a mixer is a combination lib_xua handles in its source
     (it simply stops scaling), but XMOS's own apps don't use it. If the phone's volume
     buttons do nothing, check that lib_xua still advertises the volume control
     (`OUTPUT_VOLUME_CONTROL`), and the console's `volume` line.
7. **USB IDs.** The firmware uses XMOS's evaluation VID/PID, which is fine for your own use.
   Get your own before making more than a handful.
8. **Plug length.** The notch takes a plug body 9 mm wide and 35 mm long, measured from where
   it meets the jack. If your 35 mm included the metal tip, the notch is simply about 14 mm
   longer than it needs to be. A plug up to about 11 mm thick still fits.
9. **Buttons.** The firmware side was not built or run here (see 6). The HID report follows
   lib_xua's own media-key example, so iOS, Android and desktops should treat them as normal
   media keys, but try each key once before closing up the case.
10. **TPS25751 configuration (rev 2.4).** The settings in `firmware/docs/tps25751_config.md`
    and the firmware's load sequence (4CC tasks `PBMs`, `PBMc`) follow TI's documentation for
    the TPS25751 and its host-interface reference, but neither was run on a real chip. The
    register bits the firmware polls (Status 0x1A, PD Status 0x40, GPIO Status 0x72) are worth
    checking against the current TRM before the first build. Without the image the board still
    works, just without charge-through.
11. **Charge-through limits.** Unplugging the charger while it is charging the phone resets
    the board: the music stops for a second or two while the phone takes over the power again
    and reconnects the DAC (there is no fast role swap). The power-role swap also depends on
    the phone: USB PD lets a phone refuse it, and then the board simply keeps running from the
    phone without charging it. Try it with your phone before relying on it.
12. **U14 footprint.** The TPS25751S comes in TI's RSM package (4 × 4 mm VQFN-32, 0.4 mm pitch).
    The board uses KiCad's 4 × 4 mm, 0.4 mm-pitch QFN-32 footprint with a 2.8 × 2.8 mm exposed
    pad. Lay TI's RSM land pattern over it once, especially the exposed-pad size and the paste
    openings.
13. **Plug-detect polarity.** J2's tip switch (TN on the PJ-31060, as on the old CUI jack) is normally closed to the tip contact and opens
    when a plug goes in; R41 then pulls HP_DET high, so the firmware sets the CS43131's inverted
    detect mode (`HP_DETECT_INVERT 1` in `board.h`). If plug and unplug read the wrong way round
    on a built board (the LED stays off with music playing, or Play/Pause fires on plug-in),
    set it to 0. To switch pause-on-unplug off altogether, set `PAUSE_ON_UNPLUG 0`. DS1155 lets
    HP_DETECT swing anywhere from the negative charge-pump rail up to VP, so tying it to the
    left output through the switch is fine. Its input needs at least 0.93 × VP to read high and
    sinks up to 2.9 µA, so R41 (47 kΩ to the same 3.3 V VP rail) leaves it 0.14 V below VP,
    above the threshold with some margin. Don't make R41 much larger than 68 kΩ.
14. **CS43131 DSD, load measurement, filters and volume.** The DoP switch-over (DSD path on the
    audio serial port) and the load-measurement sequence use register values from Cirrus'
    Linux driver (`cs43130.c`), not from a board I could test. If DoP plays as noise, the PCM
    path still works; if a load reads wrong, `AUTO_GAIN 0` fixes the output at 1.73 V. The
    filter, volume, mute, swap and invert bits (PCM_FILT_OPT, PCM_VOL_A/B, PCM_PATH_CTL_1/2)
    follow DS1155's register summary. Which of A and B is the left channel is assumed (A); if
    balance or `inv_l` act on the wrong side, swap `DL_VOL_A`/`DL_VOL_B` in `dac_logic.c`.
15. **The 100 µF capacitors.** C72 and C73 (1206, 6.3 V X5R) keep only a quarter to a third of
    their rated capacitance at 5 V, so the charger-side bulk is well below the 2 × 100 µF TI
    shows for PP5V. It matters mostly for the load step when the phone starts charging; 10 V
    parts in 1206 would be better if you can find them.
16. **Status LEDs (rev 3.2).** Three separate 0603 LEDs replace the Cree RGB LED (out of stock
    at LCSC). They sit side by side, so the colours come from three points 1.5 mm apart rather
    than one; under a diffusing window they still read as one light. The green is the display's
    yellow-green LED (571 nm), so the status green is the same colour as the display's lower
    levels. The resistors are set for about 1 mA each (1.5 k red and green, 470 Ω blue);
    change them if one colour looks much brighter than the others.
17. **Level estimates.** SPL, the safety limits, loudness and the dose all rest on the
    headphone sensitivity. Set it for each pair with the dev console. The assumed values
    (115 / 105 / 100 dB per Vrms by load) can be 10 dB out either way, and IEM sensitivity
    figures are measured on ear simulators, not a free field like the WHO limits. Treat the dose
    as a guide, not a measurement.
18. **Spectrum display (rev 2.5; IS31FL3737B since rev 3.2).** The IS31FL3737B datasheet allows
    1.8 V ≤ VIO ≤ VCC and sets its logic thresholds as fractions of VIO (0.2 / 0.75 × VIO, tested
    at 3.6 V), so VIO on the 1.8 V I/O rail matches the bus; confirm it on the first board. The
    register values (page select with the 0xC5 unlock, the 26.7 kHz PWM code 010 in bits 5:3 of
    the configuration register, the 32 kΩ de-ghosting code 7, address 0x50 with ADDR on GND)
    follow the IS31FL3737B datasheet. The LED map does too: two on/off registers per SW line
    (CS1–CS6, CS7–CS12, bits 0–5) and 16 PWM addresses per SW line with CS7–CS12 at offsets
    8–13, as in QMK's IS31FL3737 driver; the host tests check that every LED gets its own bit and
    PWM register. The LED
    current is pulsed at the scan rate; it is filtered (R42 / C76) and returned on the right side
    of the board, but listen for it once with the display on and off on sensitive IEMs, or
    measure it with the test generator off and the console's `set display 1/0`. Check the LED
    polarity in JLC's placement preview (cathode on pad 1, the end towards the keys).

19. **Headset ADC (rev 3.0).** The TLV320ADC3120 settings come from its data sheet (SBASA91A,
    page 0 registers): I²S 32-bit target, channel 1 single-ended DC-coupled 20 kΩ at −6 dB with
    0 V–AVDD common-mode range, channel 2 differential AC-coupled 10 kΩ, MICBIAS = VREF 2.75 V,
    programmable high-pass left all-pass. Its I²C address depends on its ADDR pin, so the
    firmware takes the first of 0x4C–0x4F that answers (`magsafe_ctl.py status` shows which, on
    the *headset* line, with the contact voltage). Check on the first board: plug a headset in,
    the line should read about 1–2 V idle, near 0 with play held. The remote thresholds follow the
    CTIA / Android headset values; a remote with unusual resistors may need `V_*` in `headset.c`
    moved.
20. **Sealed parts (rev 3.0).** The Amphenol USB-C footprint and the KSC7 and PJ31060-I
    footprints come from KiCad's library; the 3D models of the three are drawn here from those
    footprints (`gen/models_rev30.py`), not vendor models. Check J2's six pads against the
    HOOYA PJ-31060 drawing on LCSC (C2939583) once: LCSC's listing only says "stereo", and the
    footprint is for the 4-pole PJ31060-I with switch.
21. **Case.** You're designing it round `magsafe_hifi_dac_board.step`. The USB-C openings in the
    rev 3.0 case came from the footprint, so hold Amphenol's drawing against yours before
    machining.
22. **Rev 3.1 parts.** The 0603 resistors and capacitors are common stock parts (UNI-ROYAL 0603WAF
    resistors at LCSC, Yageo RC0603FR on the DigiKey and TME lists; Samsung CL10 and Yageo CC0603
    capacitors), the LEDs Lite-On LTST-C191KGKT / KSKT /
    KRKT, the ESD diodes Nexperia PESD5V0S1BA in SOD-323; their prices in the order list are
    typical LCSC prices (*est.*), so check stock and price at checkout. Checked against the rev
    3.0 case with `gen/rev31_casecheck.py`: the board and its parts touch the case exactly where
    the rev 3.0 board did (USB-C seal flanges, keypad skirt, jack seal) and nowhere else.

## Board status

- Rev 3.2 checked in **KiCad 7.0.11 and KiCad 10.0.6** (zones refilled, schematic parity on):
  0 errors, 0 unconnected pads, 0 schematic/board differences, no courtyard overlaps, no pad
  closer than 2.0 mm to the edge (connectors apart). The only items left are the 199
  library-mismatch warnings below. ERC (KiCad 10): no errors, only the 92 symbol
  library-mismatch warnings.
- KiCad 10 lists warnings saying a footprint "does not match copy in library" (199 on the rev 3.2
  board), and ERC similar warnings for symbols. KiCad's libraries have been revised since KiCad
  7, which this board was built with. They are harmless. Don't run *Update Footprints from
  Library* on a routed board: it can change pad shapes under the existing tracks.
- **Rev 3.2 changes on the board.** U16 is the IS31FL3737B in KiCad's QFN-40 5 × 5 mm thermal-via
  footprint, 0.4 mm higher than the old chip so its left pins line up with the existing via
  column; the display's SW lines already ended inside the new top pads, the CS fan, the ground
  stubs into the exposed pad and the supply, I²C and ISET lines were laid again by hand. C77
  moved 0.1 mm down. The three status LEDs and their resistors stand in three columns under
  U15 with a new +3V3_USB via onto the existing bottom-side line. C45 / C46 became 0603s with
  C92 / C93 beside them; the +1V8_DAC and +1V8_A copper C92 landed on was re-routed. Everything
  else (placement, routing, planes) is rev 3.1's.
- Every copper layer has its pour: GND on F.Cu, In1 and B.Cu, and on In2 GND plus the 0.9 V
  core pour and (rev 2.4) two 5 V pours: VBUS_PHONE from J1 to U14, and VBUS_CHG from J4
  along the bottom edge and up the right side to U14 and D2. They carry the charging current,
  1.5 A, without wide top-layer tracks. In1 stays solid ground under everything. The board file
  carries the JLC04161H-7628 4-layer stack-up.
- 3D: all 254 parts have a model in `magsafe_hifi_dac.3dshapes/`, referenced through
  `${KIPRJMOD}`, so *File → Export → STEP* is complete in any KiCad version without the 3D
  library installed. KiCad 9/10 don't resolve the `KICAD6/7_3DMODEL_DIR` paths the standard
  footprints use, and KiCad's library has no model for the USB-C connector, the jack, the
  XU316 or the 208-mil flash. The USB-C model comes from KiCad's own demo projects. The jack,
  XU316 and flash models were drawn here from the footprint outlines. The jack's 5 mm height is
  approximate, so check it against CUI's drawing if a tight case fit matters. U14 uses KiCad's
  generic 4 × 4 mm QFN-32 model, the same size as the real part. The display and status LEDs
  use KiCad's own 0603 LED model and U16 KiCad's 5 × 5 mm QFN-40 model (as U13); the rev 3.1
  0603 and SOD-323 parts use KiCad's own models too.
- Rev 3.0 parts without a KiCad 3D model (the Amphenol USB-C, the PJ31060-I jack, the KSC7 keys,
  the WQFN-20 ADC) use simple models drawn here from their footprints (`gen/models_rev30.py`;
  the WQFN-20 uses KiCad's UQFN-20 3 × 3 mm body).
- **Rev 3.1 re-layout.** The 174 bigger footprints went in where the small ones were; the
  passives that then overlapped something, sat under a lid boss or came within 2 mm of the edge
  moved to the nearest free spot (170 parts moved in all, median 0.46 mm, 152 of them by 2 mm or
  less), keeping the rev 3.0 layout. Only two chips moved: U15 0.5 mm in from the edge and U6
  0.25 mm up. Three corners were placed again by hand: the five key pull-ups (R27–R31) now stand
  in one row at 1.5 mm pitch under the keys' lines, U17's VREF and AREG capacitors (C90, C86) lie
  in a row straight above their pins with C88 (DREG) beside its pin, and R45 sits left of the
  headphone lines (it had landed between them). Rev 3.0's copper stayed wherever it still fit;
  the rest was routed again (Freerouting, a grid router, and by hand round the DAC's FILT+,
  +1V8_DAC and SDIN pins). Every ground pad of a capacitor, resistor or chip has its own via to
  the ground planes within 1 mm.
- Decoupling after the re-layout: everything sits within a few millimetres of its pin as before,
  except C9 (U5's 1 µF output capacitor), now 10 mm away below C15; U5's output keeps C56
  (100 nF) right at the pin and C55 (2.2 µF) 2.5 mm away, so the LDO is still stable.
- Routing: signals on F.Cu and B.Cu only. In1 is unbroken ground under everything. GND
  stitching vias sit on a 4 mm grid, except inside the 0.9 V core pour.
- Reference designators are on the fab layer (`docs/magsafe_hifi_dac_assembly_top.pdf`), not
  the silkscreen, because the parts around the two QFNs are too tight for readable labels.
- Rev 3.0 layout (unchanged in 3.1): the key cross and your title text fill the top left over plain ground pour,
  the spectrum display and its driver the right half down to 53 mm, the DAC sits above the jack,
  and the XMOS, power and USB-C parts take the lower half. The five key lines run from the XU316
  up the middle to the cross.
- Both headphone channels leave the CS43131 upwards, run left above its capacitors and drop to
  the jack, on the top layer with no vias, as are the DAC's FILT+, VA and negative-rail
  capacitors.
- Rev 2.4 parts sit in the lower right, between the XU316 and the right edge: U14 with its FETs
  and capacitors above J3, the TCA6408A and the LED above them. J4's CC resistors and TVS are
  just above J4. The plug-detect line runs from the CS43131 to the jack's switch pin, the last
  part on the back layer, and the two ESD diodes sit right next to the jack.
- Rev 2.5 parts: the display grid (D8–D87) and U16 with R42–R44 and C76–C79 on the right.
  Rev 3.0 parts: U17 (headset ADC) with R45, R46, C80–C91 and D88 between the jack and the
  DAC's supplies; its bit and frame clocks tap the DAC's clock lines just below it.
- Designators R7–R9, C10, C13 and C16 are unused: they were the LT3042 parts in rev 2.0. C70
  is unused too.
