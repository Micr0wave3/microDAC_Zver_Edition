#!/usr/bin/env python3
"""MagSafe hi-fi DAC dev console (firmware 3.2; the WebUSB page tools/webusb/index.html does the same
in Chrome, plus the hearing test).

Talks to the board over USB vendor control requests (src/extensions/devcon.c). Needs pyusb and
libusb:  pip install pyusb   (macOS: brew install libusb; Linux: a udev rule or sudo).
Windows: libusb needs the WinUSB binding lib_xua's MS OS descriptors give the DFU interface.

  magsafe_ctl.py status                 decoded telemetry
  magsafe_ctl.py watch [seconds]        status, refreshed
  magsafe_ctl.py set NAME VALUE         e.g. set sens 118, set eq 2, set limit_db 105
  magsafe_ctl.py params                 the names "set" understands
  magsafe_ctl.py eq-import FILE         load an AutoEQ ParametricEQ.txt into the custom EQ
  magsafe_ctl.py eq-show | eq-clear
  magsafe_ctl.py gen sine 1000 -20 [lr] test generator (sine, pink, white, lr, polarity, sweep, burst)
  magsafe_ctl.py gen off
  magsafe_ctl.py pers-show                 the personal (hearing-test) EQ
  magsafe_ctl.py pers-set L0..L7 R0..R7 [balance]   gains in dB at 250 500 1k 2k 3k 4k 6k 8k Hz
  magsafe_ctl.py pers on|off
  magsafe_ctl.py measure [force]           self-measurement through the loopback plug (README)
  magsafe_ctl.py measure-show              its results
  magsafe_ctl.py save | forget | dose-reset
"""
import re
import struct
import sys
import time

VID, PID = 0x20B1, 0x0016
DC_GET_INFO, DC_GET_TELEMETRY, DC_SET_PARAM, DC_SET_BAND, DC_ACTION, DC_GET_EQ, DC_SET_PERS, DC_GET_BLOCK = range(0x60, 0x68)
DA_SAVE_NOW, DA_FORGET_PROFILES, DA_DOSE_RESET, DA_MEASURE, DA_MEASURE_ABORT = 1, 2, 3, 4, 5
BLK_MEAS, BLK_PERS = 1, 2
CUSTOM_BANDS = 10
PERS_HZ = [250, 500, 1000, 2000, 3000, 4000, 6000, 8000]
MEAS_HZ = [20, 25, 31, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600,
           2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000]
MEAS_STATES = ["idle", "preparing", "ranging", "left", "right", "noise", "done", "failed"]
MEAS_ERRORS = ["", "no loopback plug (4-pole with a mic line) in the jack", "no signal back", "too hot even at 0 dB",
               "aborted", "no stream rate", "timed out"]

PARAMS = {  # board.h P_*
    "trim": 1, "eq": 2, "xfeed": 3, "loud": 4, "balance": 5, "mono": 6, "swap": 7,
    "inv_l": 8, "inv_r": 9, "filter": 10, "sens": 11, "limit": 12, "limit_db": 13,
    "agc": 14, "agc_db": 15, "comp": 16, "custom_preamp": 32, "custom_count": 33,
    "gen_mode": 40, "gen_freq": 41, "gen_level": 42, "gen_ch": 43, "spectrum": 44,
    "idle_s": 47, "pause_unplug": 48, "auto_gain": 49, "hpf": 50, "dsp_off": 51,
    "display": 52, "disp_bright": 53, "disp_peak": 54, "disp_top": 55, "disp_step": 56,
    "mic_gain": 57, "mic": 58, "remote": 59,
    "upsample": 60, "mic_hpf": 61, "mic_gate": 62, "mic_agc": 63, "disp_mode": 64, "disp_idle": 65,
    "disp_overlay": 66, "pers": 67, "gen_trigger": 68, "mic_target": 69,
}
PARAM_HELP = {
    "trim": "DAC trim, 0.5 dB steps (0-80)", "eq": "0 flat 1 warm 2 bass 3 vocal 4 smooth 5 custom",
    "xfeed": "0 off 1 bs2b 2 head model 3 speakers in a room", "loud": "loudness 0/1",
    "balance": "0.5 dB, + = right louder",
    "filter": "0 fast linear, 1 slow linear, 2 fast minimum phase, 3 slow minimum phase, 4 NOS",
    "sens": "headphone sensitivity, dB SPL per Vrms (0 = assume from the load)",
    "limit": "peak limiter 0/1", "limit_db": "peak limit, dB SPL", "agc": "average limiter 0/1",
    "agc_db": "average limit, dB SPL", "comp": "commute compressor 0/1",
    "spectrum": "octave-band analyser 0/1", "dsp_off": "force bit-exact 0/1",
    "display": "rev 2.5 spectrum display 0/1 (also NEXT + PREV held 5 s)", "disp_bright": "display brightness 1-8",
    "disp_peak": "peak dots 0/1", "disp_top": "band level (dBFS) that lights the red LED, -30 ... 0",
    "disp_step": "dB per LED, 2-10",
    "mic_gain": "rev 3.0 headset mic gain, dB 0-42 (kept in flash)", "mic": "headset mic to the phone 0/1",
    "remote": "headset remote keys 0/1",
    "upsample": "DAC at 352.8 / 384 kHz 0/1 (kept in flash)", "mic_hpf": "mic clean-up: 100 Hz high-pass 0/1",
    "mic_gate": "mic clean-up: noise gate 0/1", "mic_agc": "mic clean-up: automatic level 0/1",
    "mic_target": "automatic level target, dBFS -30 ... -10", "pers": "personal EQ 0/1",
    "disp_mode": "0 spectrum 1 VU 2 peak 3 spectrogram 4 beat 5 life", "disp_idle": "Game of Life when idle 0/1",
    "disp_overlay": "bits: 1 volume 2 EQ curve 4 charging 8 clip", "gen_trigger": "restart a burst (any value)",
}
GEN = {"off": 0, "sine": 1, "pink": 2, "white": 3, "lr": 4, "polarity": 5, "sweep": 6, "burst": 7}
BAND = {"OFF": 0, "PK": 1, "LSC": 2, "LS": 2, "HSC": 3, "HS": 3, "LP": 4, "LPQ": 4, "HP": 5, "HPQ": 5}
FILTERS = ["fast linear", "slow linear", "fast minimum phase", "slow minimum phase", "NOS"]
RANGES = ["1 V", "1.41 V", "1.73 V"]
OCT = ["31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"]
ST = ["plugged", "playing", "hires", "dop", "fam441", "amp", "xfeed", "bypass", "loud", "comp",
      "limiting", "dose-high", "overload", "gen", "muted", "processing", "display", "headset",
      "upsampling", "speakers", "personal-eq", "measuring", "clipped"]
HS_STATES = ["empty", "settling", "3-pole (no mic)", "headset with mic"]


def dev():
    try:
        import usb.core
    except ImportError:
        sys.exit("needs pyusb: pip install pyusb")
    d = usb.core.find(idVendor=VID, idProduct=PID)
    if d is None:
        sys.exit("MagSafe Hi-Fi DAC not found (VID %04x PID %04x)" % (VID, PID))
    return d


def get(d, req, n):
    return bytes(d.ctrl_transfer(0xC0, req, 0, 0, n))


def put(d, req, value=0, index=0, data=None):
    d.ctrl_transfer(0x40, req, value & 0xFFFF, index & 0xFFFF, data or b"")


def s32(v):
    return v - (1 << 32) if v & 0x80000000 else v


def info(d):
    magic, fw, proto, tw, t0w = struct.unpack("<5I", get(d, DC_GET_INFO, 20))
    if magic != 0x4344534D:
        sys.exit("unexpected reply: not a MagSafe DAC console")
    return fw, proto, tw, t0w


def telemetry(d):
    _, _, tw, t0w = info(d)
    raw = get(d, DC_GET_TELEMETRY, 4 * (tw + t0w))
    w = struct.unpack("<%dI" % (len(raw) // 4), raw)
    return w[:tw], w[tw:]


def db(v):
    v = s32(v)
    return "-inf" if v <= -100000 else "%.1f" % (v / 100)


def status(d):
    t, t0 = telemetry(d)
    st = [n for i, n in enumerate(ST) if t[1] >> i & 1]
    p0, p1, p2 = t[6], t[7], t[8]
    fs = t[0]
    frame = t[18] or 1
    hv = t[4]
    dv = t[5]
    print("firmware %d.%d.%d   up %d s   status: %s" % (t[43] >> 16, t[43] >> 8 & 255, t[43] & 255, t[30], " ".join(st)))
    print("stream   %s Hz, %d effective bits, %s" % (fs, t[23] & 255, "DoP" if t[23] >> 8 & 1 else "PCM"))
    print("load     %s ohm, range %s, sensitivity %s" % (
        s32(t[2]) if s32(t[2]) >= 0 else "?", RANGES[min(t[3], 2)], (p1 >> 24) or "assumed"))
    print("volume   phone L -%.1f R -%.1f dB%s, DAC A -%.1f B -%.1f dB, DSD -%.1f dB%s" % (
        (hv & 255) / 2, (hv >> 8 & 255) / 2, " (muted)" if hv >> 16 & 1 else "",
        (dv & 255) / 2, (dv >> 8 & 255) / 2, (dv >> 16 & 255) / 2, " MUTE" if dv >> 24 & 1 else ""))
    print("profile  trim -%.1f dB, eq %d, xfeed %d, loud %d, balance %+.1f dB, filter %s, flags %02x" % (
        (p0 >> 16 & 255) / 2, p0 >> 24 & 15, p0 >> 28 & 3, p0 >> 30 & 1, s32((p1 & 255) << 24) / (1 << 24) / 2,
        FILTERS[min(p1 >> 16 & 15, 4)], p1 >> 8 & 255))
    print("gain     pre-gain %s dB, loudness %s dB, lost headroom %s dB" % (db(t[10]), db(t[11]), db(t[42])))
    print("safety   limit %d dB SPL -> threshold %s dBFS, limiter %s dB, avg %s dB, comp %s dB" % (
        p2 & 255, db(t[12]), db(t[13]), db(t[14]), db(t[15])))
    print("level    %s dB(A) SPL now, dose %.1f Pa2s = %.1f %% of the week, %d s listened" % (
        db(t[25]), t[26] / 1000, t[27] / 10, t[31]))
    print("meters   peak L %s R %s dBFS, clips %d, oscillator %+.2f ppm" % (db(t[20]), db(t[21]), t[22], s32(t[24]) / 100))
    print("dsp      EQ L %d%%, EQ R %d%%, stereo %d%% of a frame, analyser %d%%, overloads %d" % (
        100 * (t[16] & 0xFFFF) // frame, 100 * (t[16] >> 16) // frame, 100 * (t[17] & 0xFFFF) // frame,
        t[17] >> 16, t[19] & 0xFFFF))
    if any(s32(x) > -100000 for x in t[32:42]):
        print("spectrum " + "  ".join("%s:%s" % (OCT[i], db(t[32 + i])) for i in range(10)))
    print("USB-C    patch %d, flags %02x, swaps %d / %d   store: boot %d, seq %d, writes %d, errors %d%s, %d profiles" % (
        s32(t0[0]), t0[1], t0[2] & 255, t0[2] >> 8, t0[3], t0[4], t0[5], t0[6],
        ", NO DATA PARTITION" if t0[7] & 0x80000000 else "", t0[8]))
    ui = t0[15]
    print("display  %s%s, brightness %d, red at %d dBFS, %d dB per LED, peaks %s, frames %d, write errors %d" % (
        "on" if t0[14] & 1 else "off", "" if t0[14] & 2 else " (no driver answering)",
        (ui >> 8 & 15) or 5, 1 - (ui >> 16 & 255) if ui >> 16 & 255 else -6, (ui >> 24 & 15) or 5,
        "off" if ui & 2 else "on", t0[14] >> 16, t0[14] >> 8 & 255))
    if len(t) > 46:
        hs, mic = t[44], t[46]
        pk = mic >> 16
        print("headset  %s, contact %d mV, ADC %s, scale %s, mic %s (%s), gain %d dB, peak %s dBFS, remote %s, %d presses" % (
            HS_STATES[hs & 3], s32(t[45]), ("0x%02X" % (hs >> 8 & 255)) if hs >> 8 & 255 else "not found",
            "calibrated" if hs >> 4 & 1 else "nominal", "on" if mic >> 8 & 1 else "off",
            "live" if hs >> 5 & 1 else "gated", mic & 255, "-inf" if pk == 0xFFFF else "%.1f" % (-pk / 10),
            "on" if mic >> 9 & 1 else "off", hs >> 16))
    if len(t) > 52:
        ups, mp = t[47], t[50]
        hold = [n for i, n in enumerate(["DoP", "measuring", "overload"]) if ups >> 8 & (1 << i)]
        print("upsample %s, DAC at %d Hz (x%d)%s, upsampler %d%% of a frame, %d late frames" % (
            "on" if ups & 1 else "off", t[48], ups >> 4 & 15, (" held: " + ", ".join(hold)) if hold else "",
            100 * t[49] // frame, ups >> 16))
        g = mp & 0xFFFF
        g = g - 65536 if g & 0x8000 else g
        print("mic      clean-up: high-pass %s, gate %s%s, auto level %s (target -%d dBFS), gain now %+.1f dB" % (
            "on" if mp >> 17 & 1 else "off", "on" if mp >> 18 & 1 else "off", " (closed)" if mp >> 16 & 1 else "",
            "on" if mp >> 19 & 1 else "off", mp >> 24, g / 10))
        lv = t[52]
        print("output   RMS L %s R %s dBFS (last second)" % tuple(
            "-inf" if v == 0xFFFF else "%.1f" % (-v / 10) for v in (lv & 0xFFFF, lv >> 16)))
    print("i2c errors %d, console commands %d" % (t[28], t0[9]))


def set_param(d, name, value):
    if name not in PARAMS:
        sys.exit("unknown parameter %r (try: params)" % name)
    put(d, DC_SET_PARAM, PARAMS[name], int(value))


def eq_import(d, path):
    pre, bands = 0.0, []
    for line in open(path):
        m = re.match(r"\s*Preamp:\s*(-?[\d.]+)\s*dB", line)
        if m:
            pre = float(m.group(1))
            continue
        m = re.match(r"\s*Filter\s*\d+:\s*ON\s+(\w+)\s+Fc\s+([\d.]+)\s*Hz(?:\s+Gain\s+(-?[\d.]+)\s*dB)?(?:\s+Q\s+([\d.]+))?", line)
        if m:
            t = BAND.get(m.group(1).upper())
            if t is None:
                print("skipping filter type %s" % m.group(1))
                continue
            bands.append((t, float(m.group(2)), float(m.group(3) or 0), float(m.group(4) or 0.707)))
    if len(bands) > CUSTOM_BANDS:
        print("%d filters, the board takes %d: keeping the largest" % (len(bands), CUSTOM_BANDS))
        bands = sorted(bands, key=lambda b: -abs(b[2]))[:CUSTOM_BANDS]
        # a band left out could have needed less pre-amp; the original pre-amp is kept (safe)
    for i, (t, f, g, q) in enumerate(bands):
        put(d, DC_SET_BAND, 0, 0, struct.pack("<BBHhH", i, t, int(round(f)), int(round(g * 10)), int(round(q * 1000))))
        time.sleep(0.02)
    set_param(d, "custom_preamp", int(round(min(pre, 0.0) * 10)))
    set_param(d, "custom_count", len(bands))
    set_param(d, "eq", 5)
    print("loaded %d bands, pre-amp %.1f dB, custom EQ selected" % (len(bands), pre))


def eq_show(d):
    raw = get(d, DC_GET_EQ, 4 * (2 + 4 * CUSTOM_BANDS))
    w = struct.unpack("<%dI" % (len(raw) // 4), raw)
    names = {0: "OFF", 1: "PK", 2: "LSC", 3: "HSC", 4: "LP", 5: "HP"}
    print("custom EQ: %d bands, pre-amp %.1f dB" % (w[0], s32(w[1]) / 10))
    for i in range(min(w[0], (len(w) - 2) // 4)):
        t, f, g, q = w[2 + 4 * i: 6 + 4 * i]
        print("  %d: %-3s %6d Hz %+5.1f dB Q %.2f" % (i + 1, names.get(t, "?"), f, s32(g) / 10, q / 1000))


def s16(v):
    return v - 65536 if v & 0x8000 else v


def block(d, bid, words):
    raw = bytes(d.ctrl_transfer(0xC0, DC_GET_BLOCK, bid, 0, 4 * words))
    return struct.unpack("<%dI" % (len(raw) // 4), raw)


def pers_show(d):
    w = block(d, BLK_PERS, 5)
    if len(w) < 5 or w[0] >> 24 != 0x5E:
        print("no personal EQ stored")
        return
    g = [[(w[1 + 2 * c + i // 4] >> (8 * (i % 4))) & 255 for i in range(8)] for c in range(2)]
    g = [[(v - 256 if v & 128 else v) / 2 for v in ear] for ear in g]
    bal = (w[0] >> 8) & 255
    bal = (bal - 256 if bal & 128 else bal) / 2
    print("personal EQ %s, balance %+.1f dB (+ = right louder)" % ("on" if w[0] & 1 else "off", bal))
    print("  Hz    " + " ".join("%6d" % f for f in PERS_HZ))
    for name, ear in zip(("left ", "right"), g):
        print("  %s " % name + " ".join("%+6.1f" % v for v in ear))


def pers_set(d, vals):
    if len(vals) not in (16, 17):
        sys.exit("pers-set: 8 left gains, 8 right gains (dB), then an optional balance (dB)")
    v = [float(x) for x in vals]
    bal = v[16] if len(v) == 17 else 0.0
    q = lambda x, m: max(-m, min(m, int(round(x * 2))))
    data = struct.pack("<Bb16b", 1, q(bal, 12), *[q(x, 24) for x in v[:16]])
    put(d, DC_SET_PERS, 0, 0, data)
    print("personal EQ loaded and on")


def measure(d, force):
    put(d, DC_ACTION, DA_MEASURE, 1 if force else 0)
    time.sleep(0.5)
    while True:
        t, _ = telemetry(d)
        st, pr = t[51] & 255, t[51] >> 8 & 255
        print("\r%-10s %3d %%" % (MEAS_STATES[min(st, 7)], pr), end="", flush=True)
        if st in (0, 6, 7):
            break
        time.sleep(0.5)
    print()
    measure_show(d)


def measure_show(d):
    w = block(d, BLK_MEAS, 72)
    if len(w) < 72:
        print("no results")
        return
    st, err = w[0] & 255, w[0] >> 8 & 255
    print("measurement %s%s, %d Hz, mic gain %d dB, generator %d dBFS" % (
        MEAS_STATES[min(st, 7)], (": " + MEAS_ERRORS[min(err, 6)]) if err else "", w[1], w[2] & 255,
        s16((w[2] >> 8 & 255) | (0xFF00 if w[2] >> 8 & 128 else 0))))
    if st != 6:
        return
    print("1 kHz    L %.1f R %.1f dBFS at the ADC, balance %+.2f dB" % (
        s16(w[3] & 0xFFFF) / 100, s16(w[3] >> 16) / 100, s16(w[6] & 0xFFFF) / 100))
    print("THD+N    L %.1f R %.1f dB at 1 kHz, noise floor %.1f dBFS" % (
        s16(w[4] & 0xFFFF) / 100, s16(w[4] >> 16) / 100, s16(w[5] & 0xFFFF) / 100))
    print("    Hz    L dB   R dB   THD+N L  THD+N R")
    for i, f in enumerate(MEAS_HZ):
        v = [s16((w[base + i // 2] >> (16 * (i & 1))) & 0xFFFF) for base in (8, 24, 40, 56)]
        print("  %5d " % f + " ".join("   n/a" if x == -32768 else "%+6.2f" % (x / 100) for x in v[:2])
              + "  " + "  ".join("   n/a" if x == -32768 else "%6.1f" % (x / 100) for x in v[2:]))


def main(a):
    if not a or a[0] in ("-h", "--help", "help"):
        print(__doc__)
        return
    if a[0] == "params":
        for k in PARAMS:
            print("  %-14s %s" % (k, PARAM_HELP.get(k, "")))
        return
    d = dev()
    c = a[0]
    if c == "status":
        status(d)
    elif c == "watch":
        period = float(a[1]) if len(a) > 1 else 1.0
        while True:
            print("\033[2J\033[H", end="")
            status(d)
            time.sleep(period)
    elif c == "set" and len(a) == 3:
        set_param(d, a[1], a[2])
    elif c == "eq-import" and len(a) == 2:
        eq_import(d, a[1])
    elif c == "eq-show":
        eq_show(d)
    elif c == "eq-clear":
        set_param(d, "custom_count", 0)
        set_param(d, "eq", 0)
    elif c == "gen" and len(a) >= 2:
        mode = GEN.get(a[1])
        if mode is None:
            sys.exit("modes: " + ", ".join(GEN))
        if mode:
            set_param(d, "gen_freq", int(a[2]) if len(a) > 2 else 1000)
            set_param(d, "gen_level", int(a[3]) if len(a) > 3 else -20)
            set_param(d, "gen_ch", {"l": 1, "r": 2, "lr": 3}.get(a[4] if len(a) > 4 else "lr", 3))
        set_param(d, "gen_mode", mode)
    elif c == "pers-show":
        pers_show(d)
    elif c == "pers-set":
        pers_set(d, a[1:])
    elif c == "pers" and len(a) == 2:
        set_param(d, "pers", 1 if a[1] in ("on", "1") else 0)
    elif c == "measure":
        measure(d, len(a) > 1 and a[1] == "force")
    elif c == "measure-show":
        measure_show(d)
    elif c == "save":
        put(d, DC_ACTION, DA_SAVE_NOW)
    elif c == "forget":
        put(d, DC_ACTION, DA_FORGET_PROFILES)
    elif c == "dose-reset":
        put(d, DC_ACTION, DA_DOSE_RESET)
    else:
        print(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
