# microDAC — Zver Edition

**MagSafe Hi-Fi USB-C DAC** (project name *ParaDAC*, board silkscreen *PROJECT_MICRODAC DEVKIT_REV3.2*)

A bus-powered USB-C headphone DAC the size of a MagSafe wallet (64 × 95 mm), for IEMs, earbuds
and headsets. It clips to the back of the phone, plays bit-exact up to 32-bit / 384 kHz and DSD
(DoP), and lets the phone charge while you listen. Open hardware (KiCad) and firmware (XMOS),
made to be ordered from JLCPCB + LCSC and soldered by hand.

![Rev 3.2 board, 3D render, black solder mask](magsafe_hifi_dac/docs/render_3d.png)

| Top | Bottom (silkscreen art) |
|---|---|
| ![Rev 3.2 top](magsafe_hifi_dac/docs/render_3d_top.png) | ![Rev 3.2 bottom](magsafe_hifi_dac/docs/render_3d_bottom.png) |

*Renders: KiCad 10 from `magsafe_hifi_dac.kicad_pcb` (rev 3.2), black solder mask, white silkscreen, ENIG.*

**Current state:** board **rev 3.2**, firmware **3.5**. The board passes KiCad DRC/ERC. The
firmware has **not yet been compiled for or run on the XU316** (see [Status](#status)).

## Highlights

- **XMOS XU316** USB Audio Class 2.0 in asynchronous mode, so the DAC runs from its own clock and
  USB jitter never reaches it. No drivers needed on iOS, Android, macOS, Linux or Windows 10+.
- **Cirrus Logic CS43131**: 32-bit DAC with a built-in ground-centred headphone amp
  (130 dB dynamic range, no output capacitors), and two audio oscillators, one for each
  sample-rate family.
- **Low-noise supplies**: three TI TPS7A20 LDOs for the analog rails. The buck converters feed
  only the digital rails.
- **Charge-through**: a second USB-C port takes a 5 V charger and passes power to the phone
  (TI TPS25751 power-role swap) while the phone stays the USB host.
- **4-pole headset jack** (CTIA): the mic goes to the phone for calls (TI TLV320ADC3120), and
  the remote's buttons work as media keys. It has plug detection, so music pauses when you
  unplug.
- **Five sealed media keys** you can press through a pocket, an **RGB status light** and an
  **80-LED spectrum display** (10 octave bands, IS31FL3737B).
- **Built for rain**: IPX8 USB-C sockets and IP67 keys. A CNC aluminium case with TPU keys was
  designed for the rev 3.0 board.
- **DSP on the XMOS**: EQ presets and AutoEQ import, crossfeed, loudness, compressor, the DAC's
  filters, per-headphone settings in flash, hearing-safety limiters and a listening-dose meter,
  a hearing test with a personal EQ, upsampling, a convolution engine (AutoEQ correction, measured
  rooms), tape/tube/vinyl character, RNNoise on calls, conversation awareness and games on the
  display. DSD can be converted to PCM on the chip (firmware 3.5), so the EQ and the safety
  features work on it too. With all of it off, the audio path stays bit-exact.
- **Control** from Chrome (WebUSB control page), a Python console, or the **iPhone app**
  (`firmware/tools/ios`, built on GitHub's Macs).
- **Parts cost** about 47 CHF for one board (LCSC plus three parts from DigiKey), about 62 CHF
  with the PCB.

```
iPhone ──USB-C──▶ XMOS XU316 ──I²S──▶ CS43131 DAC + amp ──▶ 3.5 mm TRRS
   ▲                  ▲  │ I²C              ▲
   │                  │  ├─▶ status LEDs     └── TLV320ADC3120 ◀── headset mic + remote
   │ 5 V              │  └─▶ spectrum display
   └── TPS25751 ◀── 5 V charger (optional)
```

## Repository layout

| Path | What's in it |
|---|---|
| [`magsafe_hifi_dac/`](magsafe_hifi_dac/) | **The hardware project.** Its [README](magsafe_hifi_dac/README.md) is the full design document: parts and why, board details, buying, building, firmware features, buttons, LED codes and the *check before you order* list |
| `magsafe_hifi_dac/magsafe_hifi_dac.kicad_pro` / `.kicad_sch` / `.kicad_pcb` | KiCad 7 project (opens in KiCad 7–10): schematic and 4-layer board |
| `magsafe_hifi_dac/magsafe_hifi_dac_kicad.zip` | The same project as a stand-alone zip, with libraries and 3D models |
| `magsafe_hifi_dac/magsafe_hifi_dac_board.step` | Populated board as a STEP model, to design a case around |
| [`magsafe_hifi_dac/jlcpcb/`](magsafe_hifi_dac/jlcpcb/README_JLCPCB.md) | Ready-to-upload JLCPCB gerbers, plus BOM and CPL for assembly |
| `magsafe_hifi_dac/fab/` | Generic gerbers, drill and pick-and-place files for other fabs |
| `magsafe_hifi_dac/parts/` | LCSC BOM-tool order list and the parts you buy yourself |
| `magsafe_hifi_dac/docs/` | Schematic PDF, assembly drawing, renders |
| [`magsafe_hifi_dac/case/`](magsafe_hifi_dac/case/README.md) | Rev 3.0 sealed aluminium case: STEP/STL, drawings, renders, assembly notes |
| `magsafe_hifi_dac/gen/` | The Python scripts that generated the schematic, board, 3D models and case |
| `firmware/app_usb_aud_magsafe_dac/` | XMOS `lib_xua` application, firmware 3.5 |
| `firmware/patches/` | lib_xua 5.5.0 audio hub with upsampling hooks and its USB MIDI task (the app's console), copied over the fetched library at configure time |
| `firmware/test/` | Host tests for the firmware's C modules (gcc + pthreads) |
| `firmware/tools/` | `magsafe_ctl.py` USB dev console, its WebUSB twin `webusb/index.html`, the iPhone app `ios/`, `ir_design.py`, `bin2h.py`, `gen_ups_fir.py`, `gen_dsd_fir.py` |
| `firmware/docs/` | TPS25751 configuration for charge-through |

## Getting started

**Order and build a board**

1. Upload `magsafe_hifi_dac/jlcpcb/magsafe_hifi_dac_gerbers_jlcpcb.zip` to JLCPCB: 4 layers,
   1.6 mm, ENIG, black solder mask, impedance stack-up JLC04161H-7628, with a stencil.
2. Upload `magsafe_hifi_dac/parts/magsafe_hifi_dac_order_LCSC.csv` to LCSC's BOM Tool. Buy the
   XU316, the two sealed USB-C sockets and the five sealed keys from
   `parts/magsafe_hifi_dac_user_sourced.csv` (DigiKey part numbers are listed).
3. Paste, place and reflow. Nothing passive is smaller than 0603, but the QFNs (0.4 mm pitch)
   need paste and hot air or a hotplate. Check the power rails from a current-limited supply
   before you plug the board into a phone. Step-by-step instructions are in
   [Hand assembly](magsafe_hifi_dac/README.md#hand-assembly).

**Build and flash the firmware** (XMOS XTC tools 15.3+ and an XTAG-4 on the debug header J3)

```sh
cd firmware/app_usb_aud_magsafe_dac
cmake -G "Unix Makefiles" -B build        # fetches lib_xua 5.5.0, lib_audio_dsp 1.5.1, ...
xmake -C build
xflash --boot-partition-size 0x200000 --factory bin/app_usb_aud_magsafe_dac.xe
```

Later updates can go over USB with `xmosdfu`. Charge-through also needs a one-time TPS25751
configuration image, made with TI's free tool: see
[`firmware/docs/tps25751_config.md`](firmware/docs/tps25751_config.md). Without it, everything
else works.

**Host tests and dev console**

```sh
firmware/test/run_tests.sh                               # C parts of the firmware, on a PC with gcc
pip install pyusb
python3 firmware/tools/magsafe_ctl.py status             # live status, settings, EQ import, test generator
```

## Status

- **Hardware, rev 3.2:** checked in KiCad 7.0.11 and 10.0.6. DRC shows 0 errors, 0 unconnected
  pads and no schematic/board differences, and ERC shows no errors. Not built yet.
- **Firmware:** written against the lib_xua, lib_audio_dsp, lib_dfu and lib_xud sources. The C
  modules compile with gcc and pass the host tests (352 checks, RNNoise bit-exact against
  upstream), but the XC parts have never been built with
  the XMOS tools, so expect compile fixes on the first build.
- **Before ordering**, read
  [Check before you order](magsafe_hifi_dac/README.md#check-before-you-order). It lists the
  datasheet values, footprints and register settings that still need checking against real
  parts.
- The firmware uses XMOS's evaluation USB VID/PID. That's fine for personal use, but get your own
  IDs before making more than a few boards.

## Roadmap

**Done**
- [x] Rev 3.2 board: schematic and 4-layer layout, DRC/ERC clean, gerbers, BOM and CPL for JLCPCB
- [x] Silkscreen art on both sides (ART1/ART2)
- [x] Rev 3.0 sealed aluminium case design (STEP/STL, drawings)
- [x] Firmware 3.5: USB Audio 2.0 up to 32-bit/384 kHz and DoP, DSP chain, DSD-to-PCM, 352 host tests passing
- [x] Control: WebUSB page, Python console, iPhone app built on GitHub Actions
- [x] Rev 3.2 board ordered

**Next: bring-up**
- [ ] First build of the firmware with the XMOS XTC tools (`xmake`) and fix the compile errors
- [ ] Assemble the first board; check the power rails on a current-limited supply
- [ ] Flash over XTAG-4, enumerate as USB Audio on iPhone, Android, macOS, Windows and Linux
- [ ] Verify the CS43131 register setup, both audio clocks and bit-exact playback at every rate
- [ ] Spectrum display, RGB light, keys, headset mic and remote buttons
- [ ] TPS25751 configuration image and charge-through test

**Then: measure and tune**
- [ ] Measure THD+N, noise floor, dynamic range and output power into 16/32/300 Ω
- [ ] Check DSP load on the XU316 with all features on; tune the defaults
- [ ] Fit check of the rev 3.0 case with the rev 3.2 board

**Later**
- [ ] Rev 3.3 board with the fixes found during bring-up
- [ ] Own USB VID/PID before building more than a few units
- [ ] Firmware updates over USB (DFU) from the control page and the iPhone app
- [ ] Bring-up guide and measured results in this repo

## License

[MIT](LICENSE). One exception: `firmware/patches/lib_xua_5.5.0/` is a modified
XMOS `lib_xua` source and stays under the XMOS Public Licence (see its file header). Libraries
fetched at build time come under their own licences.
