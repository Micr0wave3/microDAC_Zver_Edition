#!/bin/sh
# The app's core tests: the SysEx codec, decoding, EQ maths and the hearing test, plus round trips
# against fw_sim, which is built from the firmware's own midi_sysex.c, devcon.c and profile.c.
# Needs swiftc and cc (macOS with Xcode, or Linux with a Swift toolchain). Used by the cloud build.
#   FIRMWARE_SRC=path/to/app_usb_aud_magsafe_dac/src/extensions ./test_core.sh
# Without the firmware sources (this folder on its own as a repository) it uses the copies in
# Tests/firmware, refreshed by the firmware's own packaging.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUT="${OUT:-$HERE/.build-tests}"
mkdir -p "$OUT"
SRC="${FIRMWARE_SRC:-$HERE/../../app_usb_aud_magsafe_dac/src/extensions}"
if [ ! -f "$SRC/midi_sysex.c" ]; then
    SRC="$HERE/Tests/firmware"
fi
cc -O1 -Wall -I"$SRC" -o "$OUT/fw_sim" "$HERE/Tests/fw_sim.c" "$SRC/midi_sysex.c" "$SRC/devcon.c" "$SRC/profile.c"
swiftc -O -swift-version 5 -o "$OUT/core_tests" "$HERE"/MagSafeDAC/Core/*.swift "$HERE/Tests/main.swift"
"$OUT/core_tests" "$OUT/fw_sim"
