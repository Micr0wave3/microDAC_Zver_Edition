# Ordering from JLCPCB (rev 3.2)

## Bare boards (the 50 CHF hand-soldered build)

Upload `magsafe_hifi_dac_gerbers_jlcpcb.zip` on the PCB order page:

- Layers **4**, size 64 × 95 mm (read from the gerbers), thickness **1.6 mm**. The outline has a 12 × 38 mm notch in one corner for the headphone plug. JLC mills it with the rest of the outline; its inside corners are drawn with a 1 mm radius, so the router bit can follow them exactly
- Impedance control: **yes**, stack-up **JLC04161H-7628** (the USB pair is 0.25 mm wide with a 0.15 mm gap, on the top layer over the In1 ground plane)
- Surface finish **ENIG**, so the pads for the 0.4 mm-pitch QFNs (the TPS25751's QFN-32 and the display driver's QFN-48 too) are flat
- Via covering: tented
- **Add a stencil** (framework-less is fine). It makes pasting the QFNs easy.
- Leave PCB Assembly off

Buy the parts from `../magsafe_hifi_dac_parts_order.csv`.

## Getting an assembly quote

`magsafe_hifi_dac_BOM_jlcpcb.csv` (62 lines, 250 parts) and `magsafe_hifi_dac_CPL_jlcpcb.csv`
(254 placements) are in JLC's formats and match the rev 3.2 gerbers. Since rev 3.1 every passive and LED is 0603 or bigger,
so hand assembly is easier; the 80 display LEDs are still the best reason to let JLC assemble
this one.

1. Upload the gerbers zip and set the board options as above. Quantity **2** is JLC's assembly minimum.
2. Turn on **PCB Assembly**: **Economic** PCBA, top side only. Economic takes 4-layer boards and
   0.4 mm-pitch chips like the two QFNs; Standard PCBA needs boards at least 70 × 70 mm, and this
   one is 64 mm wide.
3. Upload the BOM and the CPL. JLC matches 58 lines by their LCSC numbers (rev 3.2: every part
   except the three below is an LCSC part).
4. Three lines are not stocked by LCSC, so JLC can't match them on its own:
   - U9 (XMOS XU316-1024-QF60A-C24; DigiKey 880-XU316-1024-QF60A-C24-ND)
   - J1, J4 (Amphenol 124019772112A, the IPX8 USB-C sockets; DigiKey 664-124019772112ACT-ND)
   - SW1–SW5 (C&K KSC741J LFS, IP67 keys; DigiKey CKN10309CT-ND)

   Search each part number under **Global Sourcing**; the BOM's Manufacturer Part column has it.
   Or mark them *Do not place* and solder them yourself (the keys and sockets have big pads).
5. Optional: mark **J3** (the XTAG header) *Do not place* and hand-solder it, to save an
   extended-part fee. The rev 3.0 keys and USB-C sockets are easy to hand-solder too (big pads);
   the TLV320ADC3120 (U17, LCSC C2875075, WQFN-20 0.4 mm) is not, so let JLC place it. LCSC had
   31 in stock on 26 November 2026 (and the IS31FL3737B 26, the CS43131 14).
6. Check the placement preview, especially pin 1 of U9, U13, U10, U14, U15, U16, U17, the
   polarity of the status LEDs D7, D89, D90 and the display LEDs, the
   SOT-23 parts, the cathode bands of D1–D4, J2's six pads (the PJ-31060 in JLC's library against
   the PJ31060-I footprint), and the two staggered pad rows of J1 / J4, then read the quote.

### What drives the price

From JLC's [assembly price page](https://jlcpcb.com/help/article/pcb-assembly-price), read on 12 November 2026:

| Fee | Economic PCBA |
|---|---|
| Setup | $8.18 per order |
| Stencil | $1.53 |
| Soldering | $0.0016 per joint (about 620 joints per board) |
| Extended-part feeder loading | $3.07 per unique Extended part |

The chips, connectors and inductor are Extended parts (every one I looked up was), as are a few
of the passives, the TVS and ESD diodes, so expect about 20–24 unique Extended lines. The feeder fees, the CS43131 and the globally sourced XU316 make up
most of the assembly quote. Basic resistors and capacitors carry no feeder fee.

## Notes

- Assembly is outside the 50 CHF hand-soldered budget, because of the setup and feeder fees and the 2-board minimum.
- The CPL rotations follow the community JLC rotation table (17 parts corrected; the rev 3.0 parts J1, J2, J4, U17 and the keys aren't in it, so check them in the preview). JLC's placement preview is the final check. On rev 2.5, look at the display there: every LED's cathode mark towards the keys (the top of the board), and U16's pin-1 dot at its top-right corner.
