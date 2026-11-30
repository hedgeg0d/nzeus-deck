#!/bin/bash
# Builds umtprd (uMTP-Responder) for NZEUS Deck: the small program that lets a
# PC see the console as a "portable device" (MTP, like a phone) and copy games
# onto the SD card over the USB cable. One static file: "umtprd-mipsel".
#
# uMTP-Responder by Viveris Technologies, GPL-3.0 (the same licence text as
# this repository's LICENSE): https://github.com/viveris/uMTP-Responder
# Pinned: release umtprd-1.8.1 (commit 8f87f7b19034055e2665eaaf07f84a41aa5f25e0),
# GitHub's tarball of that tag, checked against the SHA-256 below.
# Two small changes, in umtprd-nzeus.patch next to this file:
#   1. the console's kernel has no POSIX message queues (CONFIG_POSIX_MQUEUE is
#      off): without the patch umtprd stops at once. With it, it runs without
#      its "-cmd:" control channel and keeps to one copy with a lock file.
#   2. a file or folder name sent by the PC can never contain "/" and is never
#      just "." or "..": nothing can be written outside the shared folders.
#
# Usage (WSL Ubuntu, from the repository folder):
#   sudo apt install gcc-mipsel-linux-gnu qemu-user gcc      (once)
#   bash ports/r36s-hichip/usbmtp/build-umtprd.sh [TARBALL]
# TARBALL default: ~/r36s/downloads/umtprd-1.8.1.tar.gz, downloaded the first
# time. A tarball is always sha256-checked before it is unpacked.
#   BUILD_DIR=DIR   where the building happens (default ~/r36s/build/umtprd)
# Output: ports/r36s-hichip/usbmtp/umtprd-mipsel (git-ignored) + SHA256SUMS +
# build-info.txt. PC build only: nothing is uploaded, nothing touches a device.
set -euo pipefail
VER=1.8.1
SHA=6f57f61a1993059bcdd5f598d8c2a3888991497ef42ba3594947f00bd7746b1f
URL=https://github.com/viveris/uMTP-Responder/archive/refs/tags/umtprd-$VER.tar.gz
# the release date of umtprd-1.8.1 (2025-10-29): the build date written into the
# program, so every build of the same source is the same file byte for byte
export SOURCE_DATE_EPOCH=1761696000
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
SRC=${1:-$HOME/r36s/downloads/umtprd-$VER.tar.gz}
B=${BUILD_DIR:-$HOME/r36s/build/umtprd}
CROSS=mipsel-linux-gnu-
# Same CPU flags as our other console programs: MIPS32 release 2, tuned for the 74Kc.
ARCH="-march=mips32r2 -mtune=74kc"
OUT=$HERE/umtprd-mipsel

# the release tarball: downloaded once (only the default path), then always sha256-checked
if test -z "${1:-}" && ! test -e "$SRC"; then
    echo "== 0. download $URL"
    mkdir -p "$(dirname "$SRC")"
    curl -fsSL --proto '=https' --tlsv1.2 -o "$SRC.part" "$URL"
    echo "$SHA  $SRC.part" | sha256sum -c - || { rm -f "$SRC.part"; echo "download has the wrong sha256"; exit 1; }
    mv -f "$SRC.part" "$SRC"
fi

echo "== 1. fresh source copy in $B/src (+ umtprd-nzeus.patch)"
echo "$SHA  $SRC" | sha256sum -c -
rm -rf "$B" && mkdir -p "$B/src"
tar xzf "$SRC" -C "$B/src" --strip-components=1
grep -q "v$VER" "$B/src/Release-notes.txt" || { echo "not uMTP-Responder $VER"; exit 1; }
cmp -s "$B/src/LICENSE" "$REPO/LICENSE" || { echo "uMTP-Responder's LICENSE is not the GPL-3.0 text in LICENSE"; exit 1; }
(cd "$B/src" && patch -p1 --no-backup-if-mismatch < "$HERE/umtprd-nzeus.patch")

echo "== 2. static MIPS build with ${CROSS}gcc"
# Ubuntu's MIPS linker marks the stack executable by default; ask for a normal stack.
cp -a "$B/src" "$B/mips"
(cd "$B/mips" && CFLAGS="$ARCH" LDFLAGS="-static -Wl,-z,noexecstack" \
    make CC=${CROSS}gcc -j"$(nproc)" > "$B/make-mips.log" 2>&1) || { tail -30 "$B/make-mips.log"; exit 1; }
${CROSS}strip -o "$OUT" "$B/mips/umtprd"

echo "== 3. checks"
# Static (no interpreter), MIPS32r2 little-endian, stack not executable.
${CROSS}readelf -h "$OUT" | grep -E "Class|Data|Machine|Flags"
${CROSS}readelf -lW "$OUT" > "$B/segments.txt"
! grep -q INTERP "$B/segments.txt"
grep '^  GNU_STACK' "$B/segments.txt" | grep -q ' RW  '
size=$(stat -c %s "$OUT")
test "$size" -lt 2097152 || { echo "too big: $size bytes"; exit 1; }
# the patch is in the program
grep -q "No message queue: running without -cmd:" "$OUT" || { echo "umtprd-nzeus.patch is missing from the program"; exit 1; }

echo "== 4. tests on this PC (no USB)"
bash "$HERE/tests/test-umtprd-build.sh" "$B" "$OUT"

echo "== 5. record"
(cd "$HERE" && sha256sum umtprd-mipsel > SHA256SUMS)
{
    echo "uMTP-Responder $VER (tag umtprd-$VER), static, stripped, $size bytes"
    echo "source: $URL"
    echo "source sha256: $SHA"
    echo "changes: ports/r36s-hichip/usbmtp/umtprd-nzeus.patch (no POSIX message queues; safe file names)"
    echo "compiler: $(${CROSS}gcc --version | head -1)"
    echo "flags: $ARCH -O3 (upstream Makefile) -static -Wl,-z,noexecstack, SOURCE_DATE_EPOCH=$SOURCE_DATE_EPOCH"
    echo "sha256: $(cut -d' ' -f1 "$HERE/SHA256SUMS")"
} > "$HERE/build-info.txt"
cat "$HERE/build-info.txt"
echo 'UMTPRD_PC_BUILD_COMPLETE: not yet run on the console.'
