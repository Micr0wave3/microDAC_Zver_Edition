"""Impulse responses for the MagSafe DAC's convolution engine (firmware 3.4).

Used by magsafe_ctl.py; the control page (webusb/index.html) and the iPhone app (ios/.../IrDesign.swift)
do exactly the same, step for step, and the tests check the three agree.

Headphone correction from AutoEQ data, designed at 48 kHz (the DAC resamples to the stream rate):

  ParametricEQ.txt   Preamp + Filter lines, the response worked out with the RBJ formulas the firmware
                     and the EQ pages use (any number of filters: no ten-band limit here)
  GraphicEQ.txt      "GraphicEQ: 20 -2.1; 21 -2.0; ..." (Equalizer APO's graphic EQ)
  a CSV              AutoEQ's results CSV (its "equalization" column), or plain "frequency,gain" lines

  The gains go on a 16384-point grid (log-frequency interpolation, held flat beyond the ends,
  -30 ... +20 dB), then
    minimum phase  the real-cepstrum method: 2048 taps (43 ms), the last 256 faded; no delay
    linear phase   frequency sampling, 1535 taps under a Hann window: a 16 ms delay, and it fits the
                   engine at every rate up to 96 kHz

WAV files (16/24/32-bit integer or 32/64-bit float) are taken as they are: 1 or 2 channels an EQ
(left, right) or, with kind "room", a symmetric room (ipsilateral, contralateral); 4 channels a
room (LL, LR, RL, RR, the first letter the speaker). They're cut to what the engine can use.

Every IR goes over as 16-bit taps and a gain: the true IR is taps / 32768 * 10^(gain / 2000).
"""
import math
import re
import struct

FS = 48000
NFFT = 16384
MIN_TAPS, MIN_FADE = 2048, 256
LIN_TAPS = 1535
DB_MIN, DB_MAX = -30.0, 20.0
KIND = {"eq2": 1, "room": 2, "room4": 3}
PATHS = {1: 2, 2: 2, 3: 4}
CAPS = {1: 3072, 2: 3072, 3: 2048}       # taps per path the engine runs at its lowest rate (44.1 kHz)
MAX_TAPS, MAX_SAMPLES = 16384, 32768     # ir_store.h

BAND = {"PK": 1, "PEQ": 1, "LSC": 2, "LS": 2, "HSC": 3, "HS": 3, "LP": 4, "LPQ": 4, "HP": 5, "HPQ": 5}


def band_db(t, f0, gain, q, fs, f):
    """RBJ cookbook magnitude in dB (as dsp_design.c dsp_band_db and the EQ pages)."""
    if not t:
        return 0.0
    f0 = min(max(f0, 10.0), 0.45 * fs)
    q = min(max(q, 0.1), 12.0)
    gain = min(max(gain, -24.0), 12.0)
    w0 = 2 * math.pi * f0 / fs
    cw, al, A = math.cos(w0), math.sin(w0) / (2 * q), 10 ** (gain / 40)
    sa = 2 * math.sqrt(A) * al
    if t == 1:
        b0, b1, b2, a0, a1, a2 = 1 + al * A, -2 * cw, 1 - al * A, 1 + al / A, -2 * cw, 1 - al / A
    elif t == 2:
        b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw)
        b2 = A * ((A + 1) - (A - 1) * cw - sa); a0 = (A + 1) + (A - 1) * cw + sa
        a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sa
    elif t == 3:
        b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw)
        b2 = A * ((A + 1) + (A - 1) * cw - sa); a0 = (A + 1) - (A - 1) * cw + sa
        a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sa
    elif t == 4:
        b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = b0; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al
    else:
        b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al
    w = 2 * math.pi * f / fs
    c1, s1, c2, s2 = math.cos(w), -math.sin(w), math.cos(2 * w), -math.sin(2 * w)
    nr, ni = b0 + b1 * c1 + b2 * c2, b1 * s1 + b2 * s2
    dr, di = a0 + a1 * c1 + a2 * c2, a1 * s1 + a2 * s2
    return 10 * math.log10((nr * nr + ni * ni) / (dr * dr + di * di))


def parse_response(text):
    """AutoEQ text in any of the three forms -> a function f -> dB (and a short description)."""
    m = re.search(r"GraphicEQ:\s*(.*)", text)
    if m:
        pts = []
        for item in m.group(1).split(";"):
            v = item.split()
            if len(v) >= 2:
                pts.append((float(v[0]), float(v[1])))
        return _interp(pts), "graphic EQ, %d points" % len(pts)
    if re.search(r"^\s*Filter\s*\d*\s*:", text, re.M | re.I):
        pre, bands = 0.0, []
        for line in text.splitlines():
            t = line.split()
            if not t:
                continue
            if t[0].lower().startswith("preamp"):
                for x in t[1:]:
                    try:
                        pre = float(x)
                        break
                    except ValueError:
                        pass
                continue
            if t[0].lower().startswith("filter") and "ON" in [x.upper() for x in t]:
                i = [x.upper() for x in t].index("ON")
                typ = BAND.get(t[i + 1].upper()) if i + 1 < len(t) else None
                low = [x.lower() for x in t]

                def val(k, d=None):
                    return float(t[low.index(k) + 1]) if k in low and low.index(k) + 1 < len(t) else d
                if typ and val("fc") is not None:
                    bands.append((typ, val("fc"), val("gain", 0.0), val("q", 0.707)))
        return (lambda f: pre + sum(band_db(b[0], b[1], b[2], b[3], FS, f) for b in bands),
                "parametric EQ, %d filters, preamp %.1f dB" % (len(bands), pre))
    # CSV: AutoEQ's results (the equalization column) or two columns
    lines = [l.strip() for l in text.splitlines() if l.strip()]
    col, start = 1, 0
    if lines and re.match(r"[A-Za-z]", lines[0]):
        head = [h.strip().lower() for h in lines[0].split(",")]
        col = head.index("equalization") if "equalization" in head else 1
        start = 1
    pts = []
    for l in lines[start:]:
        v = l.replace(";", ",").replace("\t", ",").split(",")
        try:
            pts.append((float(v[0]), float(v[col])))
        except (ValueError, IndexError):
            pass
    if len(pts) < 2:
        raise ValueError("no AutoEQ data found (ParametricEQ.txt, GraphicEQ.txt or a CSV)")
    return _interp(pts), "response, %d points" % len(pts)


def _interp(pts):
    pts = sorted(p for p in pts if p[0] > 0)
    lf = [math.log10(p[0]) for p in pts]

    def f(x):
        if x <= pts[0][0]:
            return pts[0][1]
        if x >= pts[-1][0]:
            return pts[-1][1]
        lx = math.log10(x)
        lo, hi = 0, len(pts) - 1
        while hi - lo > 1:
            mid = (lo + hi) // 2
            if lf[mid] <= lx:
                lo = mid
            else:
                hi = mid
        t = (lx - lf[lo]) / (lf[hi] - lf[lo])
        return pts[lo][1] + t * (pts[hi][1] - pts[lo][1])
    return f


def design(response, phase="min"):
    """f -> dB into FIR taps at 48 kHz (floats, true level)."""
    import numpy as np
    k = np.arange(NFFT // 2 + 1)
    db = np.array([min(max(response(i * FS / NFFT), DB_MIN), DB_MAX) for i in k])
    if phase == "linear":
        h0 = np.fft.irfft(10 ** (db / 20), NFFT)
        half = LIN_TAPS // 2
        n = np.arange(LIN_TAPS)
        w = 0.5 - 0.5 * np.cos(2 * np.pi * (n + 1) / (LIN_TAPS + 1))
        return h0[(n - half) % NFFT] * w
    c = np.fft.irfft(db * (math.log(10) / 20), NFFT)          # real cepstrum of the magnitude
    fold = np.zeros(NFFT)
    fold[0] = c[0]
    fold[1:NFFT // 2] = 2 * c[1:NFFT // 2]
    fold[NFFT // 2] = c[NFFT // 2]
    h = np.fft.irfft(np.exp(np.fft.rfft(fold)), NFFT)[:MIN_TAPS].copy()
    i = np.arange(MIN_FADE)
    h[MIN_TAPS - MIN_FADE:] *= 0.5 + 0.5 * np.cos(np.pi * (i + 0.5) / MIN_FADE)
    return h


def quantise(paths):
    """lists of floats (one per path, true level) -> (16-bit taps tap-major, gain in 0.01 dB)."""
    peak = max(max(abs(x) for x in p) for p in paths) or 1.0
    gain = int(math.ceil(2000 * math.log10(peak)))
    scale = 32768 / 10 ** (gain / 2000)
    taps = len(paths[0])
    out = []
    for n in range(taps):
        for p in paths:
            out.append(max(-32768, min(32767, int(round(p[n] * scale)))))
    return out, gain


def usable_taps(kind, fs, n):
    """what the engine can use of an n-tap IR at rate fs (at a 44.1 kHz stream, its longest)."""
    need = int(math.ceil(CAPS[kind] * fs / 44100)) + 64
    return max(1, min(n, need, MAX_TAPS, MAX_SAMPLES // PATHS[kind]))


def read_wav(data):
    """RIFF WAVE -> (rate, [channel lists of floats])."""
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a WAV file")
    pos, fmt, body = 12, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        chunk = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", chunk[:16])
            if fmt[0] == 0xFFFE and len(chunk) >= 26:
                fmt = (struct.unpack("<H", chunk[24:26])[0],) + fmt[1:]
        elif cid == b"data":
            body = chunk
        pos += 8 + size + (size & 1)
    if not fmt or body is None:
        raise ValueError("WAV without fmt or data")
    code, ch, rate, _, _, bits = fmt
    bps = bits // 8
    n = len(body) // (bps * ch)
    chans = [[0.0] * n for _ in range(ch)]
    for i in range(n):
        for c in range(ch):
            o = (i * ch + c) * bps
            b = body[o:o + bps]
            if code == 3:
                v = struct.unpack("<f" if bps == 4 else "<d", b)[0]
            elif bps == 2:
                v = struct.unpack("<h", b)[0] / 32768
            elif bps == 3:
                v = int.from_bytes(b, "little", signed=True) / 8388608
            elif bps == 4:
                v = struct.unpack("<i", b)[0] / 2147483648
            else:
                raise ValueError("%d-bit samples" % bits)
            chans[c][i] = v
    if code not in (1, 3):
        raise ValueError("WAV format %d (PCM or float only)" % code)
    return rate, chans


def header(kind, taps, gain, fs, name):
    """the 24 bytes of DIR_BEGIN."""
    nm = name.encode("utf-8")[:12].ljust(12, b"\0")
    return struct.pack("<BBBBHhI", kind, PATHS[kind], 0, 0, taps, gain, fs) + nm
