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

# the overload guard measures wall-clock time here, which a busy PC inflates: keep it out of the way
CFLAGS="-O2 -g -Wall -Wno-unused-function -DDSP_LOAD_LIMIT_PCT=100000 -I$HERE -I$SRC/extensions -I$SRC/core -I$OUT/fake -I$OUT/adsp/api -I$XMATH/lib_xcore_math/api"
gcc $CFLAGS -o "$OUT/fw_tests" \
    "$HERE/test_main.c" "$HERE/host_shim.c" \
    "$SRC/extensions/dsp.c" "$SRC/extensions/dsp_design.c" "$SRC/extensions/dac_logic.c" \
    "$SRC/extensions/profile.c" "$SRC/extensions/buttons.c" "$SRC/extensions/settings_store.c" \
    "$SRC/extensions/flash_port.c" "$SRC/extensions/devcon.c" "$SRC/extensions/hostvol.c" \
    "$SRC/extensions/display.c" "$SRC/extensions/headset.c" \
    "$SRC/extensions/dsp_ups.c" "$SRC/extensions/meas.c" \
    "$OUT/adsp/src/control/biquad.c" "$OUT/adsp/src/control/drc.c" \
    "$OUT/adsp/src/dsp/biquad.c" "$OUT/adsp/src/dsp/cascaded_biquads.c" \
    -lpthread -lm
"$OUT/fw_tests"
