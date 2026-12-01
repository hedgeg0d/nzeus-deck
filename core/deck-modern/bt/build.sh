#!/bin/bash
# Builds nzeus-bt, NZEUS Deck's Bluetooth program for the SD Debian, and tests it.
#   nzeus-bt-mipsel         the console program (MIPS32r2, static, stripped),
#                           recorded in SHA256SUMS; the system image and the
#                           updater install it as deck-bin/nzeus-bt.bin
#   $B/nzeus-bt-fake-x86    PC test build: talks to tests/fake_kernel.py instead of the kernel
#   $B/nzeus-bt-fake-mips   the same for MIPS, run under qemu-mipsel in the tests
#   $B/unit-x86, unit-mips  unit tests of the pure parts (addresses, EIR, store, SDP)
# Then runs tests/run_tests.sh (unit + flow tests). Nothing is copied to a console.
# Run from WSL (the R36S folder):  bash core/deck-modern/bt/build.sh
#   NZBT_BUILD=DIR   where the building happens (default ~/r36s/build/nzeus-bt-modern)
#   NZBT_OUT=FILE    write the console program somewhere else (a check build:
#                    SHA256SUMS is then left alone)
#   NZBT_ARCH=arm64  the RK3326 console instead (ports/r36s-rk3326): nzeus-bt-arm64,
#                    recorded in SHA256SUMS-arm64 (Ubuntu's aarch64-linux-gnu-gcc;
#                    its tests run under qemu-aarch64). The MIPS files are left alone.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
if test "${NZBT_ARCH:-mips}" = arm64; then
    TGT=arm64
    B=${NZBT_BUILD:-~/r36s/build/nzeus-bt-modern-arm64}
    PROG=nzeus-bt-arm64
    SUMS=SHA256SUMS-arm64
    MCC=aarch64-linux-gnu-gcc
    MSTRIP=aarch64-linux-gnu-strip
    MREADELF=aarch64-linux-gnu-readelf
    ARCH="-mcpu=cortex-a35"
elif test "${NZBT_ARCH:-mips}" = mips; then
    TGT=mips
    B=${NZBT_BUILD:-~/r36s/build/nzeus-bt-modern}
    PROG=nzeus-bt-mipsel
    SUMS=SHA256SUMS
    T=~/r36s/mipsel-buildroot-linux-gnu_sdk-buildroot
    MCC=$T/opt/ext-toolchain/bin/mips-mti-linux-gnu-gcc
    MSTRIP=$T/opt/ext-toolchain/bin/mips-mti-linux-gnu-strip
    MREADELF=$T/opt/ext-toolchain/bin/mips-mti-linux-gnu-readelf
    SYSROOT=$T/mipsel-buildroot-linux-gnu/sysroot
    ARCH="-mips32r2 -march=mips32r2 -mtune=74kc -mfp32 -mhard-float -EL --sysroot=$SYSROOT"
else
    echo "NZBT_ARCH must be mips (default) or arm64"; exit 1
fi
OUT=${NZBT_OUT:-$HERE/$PROG}
WARN="-Wall -Wextra -Wno-unused-parameter -Wno-format-truncation"   # (long device names are cut on purpose)
SRC="main.c util.c eir.c store.c mgmt.c sdp.c hid.c hogp.c io.c sbc.c a2dp.c"
LIBSRC="util.c eir.c store.c sdp.c sbc.c"
mkdir -p "$B"

# copy sources to the Linux disk first (paths with spaces + faster); the
# compiler always sees the same paths, so the program is the same byte for byte
rm -rf "$B/src" && mkdir -p "$B/src" && cp "$HERE"/src/*.c "$HERE"/src/*.h "$B/src/" && cp "$HERE/tests/unit_tests.c" "$B/src/"
cd "$B/src"

$MCC $ARCH -Os $WARN -Werror -static -o "$B/nzeus-bt-$TGT" $SRC
$MSTRIP "$B/nzeus-bt-$TGT"
# test builds (fake kernel); -g so a crash in the tests is easy to find
gcc -O1 -g $WARN -Werror -DNZBT_FAKE -fsanitize=address,undefined -o "$B/nzeus-bt-fake-x86" $SRC
$MCC $ARCH -O1 $WARN -Werror -static -DNZBT_FAKE -o "$B/nzeus-bt-fake-$TGT" $SRC
gcc -O1 -g $WARN -Werror -fsanitize=address,undefined -I. -o "$B/unit-x86" unit_tests.c $LIBSRC
$MCC $ARCH -O1 $WARN -Werror -static -I. -o "$B/unit-$TGT" unit_tests.c $LIBSRC

NZBT_BUILD="$B" NZBT_ARCH="$TGT" bash "$HERE/tests/run_tests.sh"

cp "$B/nzeus-bt-$TGT" "$OUT"
if test -z "${NZBT_OUT:-}"; then
    (cd "$HERE" && sha256sum "$PROG" > "$SUMS")
fi
ls -la "$OUT"
$MREADELF -h "$OUT" | grep -E "Machine|Flags" | sed 's/^ */   /'
sha256sum "$OUT"
echo "NZEUS_BT_BUILD_DONE (PC only: needs a console test with the dongle)"
