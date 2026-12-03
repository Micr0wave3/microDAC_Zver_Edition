#!/usr/bin/env python3
"""MagSafe hi-fi DAC dev console (firmware 2.5).

Talks to the board over USB vendor control requests (src/extensions/devcon.c). Needs pyusb and
libusb:  pip install pyusb   (macOS: brew install libusb; Linux: a udev rule or sudo).
Windows: libusb needs the WinUSB binding lib_xua's MS OS descriptors give the DFU interface.

  magsafe_ctl.py status                 decoded telemetry
  magsafe_ctl.py watch [seconds]        status, refreshed
  magsafe_ctl.py set NAME VALUE         e.g. set sens 118, set eq 2, set limit_db 105
  magsafe_ctl.py params                 the names "set" understands
  magsafe_ctl.py eq-import FILE         load an AutoEQ ParametricEQ.txt into the custom EQ
  magsafe_ctl.py eq-show | eq-clear
  magsafe_ctl.py gen sine 1000 -20 [lr] test generator (sine, pink, white, lr, polarity, sweep)
  magsafe_ctl.py gen off
  magsafe_ctl.py save | forget | dose-reset
"""
import re
import struct
import sys
import time

VID, PID = 0x20B1, 0x0016
DC_GET_INFO, DC_GET_TELEMETRY, DC_SET_PARAM, DC_SET_BAND, DC_ACTION, DC_GET_EQ = range(0x60, 0x66)
DA_SAVE_NOW, DA_FORGET_PROFILES, DA_DOSE_RESET = 1, 2, 3

PARAMS = {  # board.h P_*
    "trim": 1, "eq": 2, "xfeed": 3, "loud": 4, "balance": 5, "mono": 6, "swap": 7,
    "inv_l": 8, "inv_r": 9, "filter": 10, "sens": 11, "limit": 12, "limit_db": 13,
    "agc": 14, "agc_db": 15, "comp": 16, "custom_preamp": 32, "custom_count": 33,
    "gen_mode": 40, "gen_freq": 41, "gen_level": 42, "gen_ch": 43, "spectrum": 44,
    "idle_s": 47, "pause_unplug": 48, "auto_gain": 49, "hpf": 50, "dsp_off": 51,
    "display": 52, "disp_bright": 53, "disp_peak": 54, "disp_top": 55, "disp_step": 56,
    "mic_gain": 57, "mic": 58, "remote": 59,
}
PARAM_HELP = {
    "trim": "DAC trim, 0.5 dB steps (0-80)", "eq": "0 flat 1 warm 2 bass 3 vocal 4 smooth 5 custom",
    "xfeed": "0 off 1 bs2b 2 head model", "loud": "loudness 0/1", "balance": "0.5 dB, + = right louder",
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
}
GEN = {"off": 0, "sine": 1, "pink": 2, "white": 3, "lr": 4, "polarity": 5, "sweep": 6}
BAND = {"OFF": 0, "PK": 1, "LSC": 2, "LS": 2, "HSC": 3, "HS": 3, "LP": 4, "LPQ": 4, "HP": 5, "HPQ": 5}
FILTERS = ["fast linear", "slow linear", "fast minimum phase", "slow minimum phase", "NOS"]
RANGES = ["1 V", "1.41 V", "1.73 V"]
OCT = ["31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"]
ST = ["plugged", "playing", "hires", "dop", "fam441", "amp", "xfeed", "bypass", "loud", "comp",
      "limiting", "dose-high", "overload", "gen", "muted", "processing", "display", "headset"]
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
    if len(bands) > 6:
        print("%d filters, the board takes 6: keeping the six largest" % len(bands))
        bands = sorted(bands, key=lambda b: -abs(b[2]))[:6]
        # a band left out could have needed less pre-amp; the original pre-amp is kept (safe)
    for i, (t, f, g, q) in enumerate(bands):
        put(d, DC_SET_BAND, 0, 0, struct.pack("<BBHhH", i, t, int(round(f)), int(round(g * 10)), int(round(q * 1000))))
        time.sleep(0.02)
    set_param(d, "custom_preamp", int(round(min(pre, 0.0) * 10)))
    set_param(d, "custom_count", len(bands))
    set_param(d, "eq", 5)
    print("loaded %d bands, pre-amp %.1f dB, custom EQ selected" % (len(bands), pre))


def eq_show(d):
    raw = get(d, DC_GET_EQ, 104)
    w = struct.unpack("<26I", raw)
    names = {0: "OFF", 1: "PK", 2: "LSC", 3: "HSC", 4: "LP", 5: "HP"}
    print("custom EQ: %d bands, pre-amp %.1f dB" % (w[0], s32(w[1]) / 10))
    for i in range(min(w[0], 6)):
        t, f, g, q = w[2 + 4 * i: 6 + 4 * i]
        print("  %d: %-3s %6d Hz %+5.1f dB Q %.2f" % (i + 1, names.get(t, "?"), f, s32(g) / 10, q / 1000))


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
