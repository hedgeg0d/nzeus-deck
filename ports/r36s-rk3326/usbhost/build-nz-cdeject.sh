#!/bin/sh
# build-nz-cdeject.sh - build nz-cdeject for this console (static 64-bit ARM)
# from the SAME source the HiChip port uses (ports/r36s-hichip/usbhost/nz-cdeject.c),
# then write SHA256SUMS. apply-overlay.sh installs it as /usr/local/sbin/nz-cdeject
# only if the file still matches SHA256SUMS.
#   sh ports/r36s-rk3326/usbhost/build-nz-cdeject.sh      (needs aarch64-linux-gnu-gcc)
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/../../r36s-hichip/usbhost/nz-cdeject.c
aarch64-linux-gnu-gcc -static -O2 -Wall -Wextra -o "$HERE/nz-cdeject-arm64" "$SRC"
aarch64-linux-gnu-strip "$HERE/nz-cdeject-arm64"
(cd "$HERE" && sha256sum nz-cdeject-arm64 > SHA256SUMS)
cat "$HERE/SHA256SUMS"
