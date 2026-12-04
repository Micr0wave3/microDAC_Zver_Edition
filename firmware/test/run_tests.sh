#!/bin/sh
# Build and run the host tests for the firmware's C modules (gcc, pthreads).
#   LIB_AUDIO_DSP=path/to/lib_audio_dsp LIB_XCORE_MATH=path/to/lib_xcore_math ./run_tests.sh
# Defaults: the copies the XMOS build fetches into firmware/ (cmake configure), else a fresh clone.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
FW=$(cd "$HERE/.." && pwd)
SRC="$FW/app_usb_aud_magsafe_dac/src"
OUT="${OUT:-$HERE/build}"
mkdir -p "$OUT"

ADSP="${LIB_AUDIO_DSP:-$FW/lib_audio_dsp}"
XMATH="${LIB_XCORE_MATH:-$FW/lib_xcore_math}"
if [ ! -d "$ADSP/lib_audio_dsp" ]; then
    ADSP="$OUT/lib_audio_dsp"
fi
if [ ! -d "$ADSP/lib_audio_dsp" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch v1.5.1 https://github.com/xmos/lib_audio_dsp.git "$OUT/lib_audio_dsp"
    ADSP="$OUT/lib_audio_dsp"
fi
if [ ! -d "$XMATH/lib_xcore_math" ]; then
    XMATH="$OUT/lib_xcore_math"
fi
if [ ! -d "$XMATH/lib_xcore_math" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch v2.4.1 https://github.com/xmos/lib_xcore_math.git "$OUT/lib_xcore_math"
    XMATH="$OUT/lib_xcore_math"
fi

# A host-buildable copy of lib_audio_dsp's design code: one missing semicolon on the non-xcore
# path of helpers.h, and the xcore assembly in adsp_apply_biquad_gain() written out in C.
rm -rf "$OUT/adsp" && cp -r "$ADSP/lib_audio_dsp" "$OUT/adsp"
python3 - "$OUT/adsp" <<'EOF'
import sys, re
d = sys.argv[1]
p = d + "/api/control/helpers.h"; s = open(p).read()
s = s.replace("return ((float)((1u << q) - 1)) * x + 0.5f\n", "return ((float)((1u << q) - 1)) * x + 0.5f;\n")
open(p, "w").write(s)
p = d + "/src/control/biquad.c"; s = open(p).read()
a = s.index('    int32_t ah = 0, al = 1 << (Q - 1);')
b = s.index('asm("lextract', a); b = s.index('\n', b) + 1
s = s[:a] + '''    int64_t acc = (int64_t) coeffs[i] * A_int + ((int64_t) 1 << (Q - 1));
    acc >>= Q;
    if (acc > INT32_MAX) acc = INT32_MAX;
    if (acc < INT32_MIN) acc = INT32_MIN;
    coeffs[i] = (int32_t) acc;
''' + s[b:]
open(p, "w").write(s)
EOF
mkdir -p "$OUT/fake/xcore"
printf '#pragma once\n#include <assert.h>\n#define xassert(x) assert(x)\n' > "$OUT/fake/xcore/assert.h"

# lib_xcore_math's reference C (everything but the xs3 assembly): the float FFT and vector maths
# the convolution engine uses, built once into an archive
XM="$XMATH/lib_xcore_math"
if [ ! -f "$OUT/libxmath_ref.a" ] || [ "$XM/api/xmath/xmath.h" -nt "$OUT/libxmath_ref.a" ]; then
    rm -rf "$OUT/xm" && mkdir -p "$OUT/xm"
    i=0
    for f in $(find "$XM/src" -name '*.c' ! -path '*/xs3/*' | sort); do
        i=$((i + 1))
        gcc -O2 -w -c -I"$XM/api" -I"$XM/src" -I"$XM/src/vect" -I"$XM/src/etc/xmath_fft_lut" "$f" -o "$OUT/xm/$i.o"
    done
    ar rcs "$OUT/libxmath_ref.a" "$OUT"/xm/*.o
fi

# the overload guard measures wall-clock time here, which a busy PC inflates: keep it out of the way
CFLAGS="-O2 -g -Wall -Wno-unused-function -DDSP_LOAD_LIMIT_PCT=100000 -I$HERE -I$SRC/extensions -I$SRC/core -I$OUT/fake -I$OUT/adsp/api -I$XMATH/lib_xcore_math/api"
gcc $CFLAGS ${TEST_CFLAGS:-} -o "$OUT/fw_tests" \
    "$HERE/test_main.c" "$HERE/test_34.c" "$HERE/test_35.c" "$HERE/host_shim.c" \
    "$SRC/extensions/dsd2pcm.c" "$SRC/extensions/dsp.c" "$SRC/extensions/dsp_design.c" "$SRC/extensions/dac_logic.c" \
    "$SRC/extensions/profile.c" "$SRC/extensions/buttons.c" "$SRC/extensions/settings_store.c" \
    "$SRC/extensions/flash_port.c" "$SRC/extensions/devcon.c" "$SRC/extensions/hostvol.c" \
    "$SRC/extensions/display.c" "$SRC/extensions/headset.c" \
    "$SRC/extensions/dsp_ups.c" "$SRC/extensions/meas.c" "$SRC/extensions/midi_sysex.c" \
    "$SRC/extensions/dsp_char.c" "$SRC/extensions/conv.c" "$SRC/extensions/aware.c" \
    "$SRC/extensions/sfx.c" "$SRC/extensions/beat.c" "$SRC/extensions/ir_store.c" "$SRC/extensions/ns.c" \
    "$SRC/extensions/games.c" \
    "$SRC/extensions/rnnoise/denoise.c" "$SRC/extensions/rnnoise/rnn.c" "$SRC/extensions/rnnoise/rnn_data.c" \
    "$SRC/extensions/rnnoise/pitch.c" "$SRC/extensions/rnnoise/celt_lpc.c" "$SRC/extensions/rnnoise/kiss_fft.c" \
    "$OUT/adsp/src/control/biquad.c" "$OUT/adsp/src/control/drc.c" \
    "$OUT/adsp/src/dsp/biquad.c" "$OUT/adsp/src/dsp/cascaded_biquads.c" \
    "$OUT/libxmath_ref.a" -lpthread -lm
[ -n "${NORUN:-}" ] && exit 0

# RNNoise: the DAC's port (static memory only) must give upstream v0.1.1's output, bit for bit
RNN_UP="${RNNOISE_UPSTREAM:-$OUT/rnnoise_up}"
if [ ! -d "$RNN_UP/src" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch v0.1.1 https://github.com/xiph/rnnoise.git "$RNN_UP" || true
fi
if [ -d "$RNN_UP/src" ]; then
    RP="$SRC/extensions/rnnoise"
    gcc -O2 -w -I"$RNN_UP/include" -o "$OUT/rnn_up" "$HERE/rnn_driver.c" "$RNN_UP/src/denoise.c" "$RNN_UP/src/rnn.c" \
        "$RNN_UP/src/rnn_data.c" "$RNN_UP/src/pitch.c" "$RNN_UP/src/celt_lpc.c" "$RNN_UP/src/kiss_fft.c" -lm
    gcc -O2 -w -I"$RP" -o "$OUT/rnn_port" "$HERE/rnn_driver.c" "$RP/denoise.c" "$RP/rnn.c" "$RP/rnn_data.c" \
        "$RP/pitch.c" "$RP/celt_lpc.c" "$RP/kiss_fft.c" -lm
    "$OUT/rnn_up" "$OUT/rnn_up.raw" > "$OUT/rnn_up.txt"
    "$OUT/rnn_port" "$OUT/rnn_port.raw" > "$OUT/rnn_port.txt"
    if cmp -s "$OUT/rnn_up.raw" "$OUT/rnn_port.raw" && cmp -s "$OUT/rnn_up.txt" "$OUT/rnn_port.txt"; then
        echo "PASS RNNoise port = upstream v0.1.1, bit for bit (speech probability sum $(cat "$OUT/rnn_port.txt"))"
    else
        echo "FAIL RNNoise port differs from upstream v0.1.1"
        exit 1
    fi
else
    echo "SKIP RNNoise against upstream (no copy of v0.1.1: set RNNOISE_UPSTREAM or allow the clone)"
fi
"$OUT/fw_tests"
