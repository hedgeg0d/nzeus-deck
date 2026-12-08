#!/bin/bash
# make-release-rk3326.sh - builds the NZEUS Deck download for the R36S with a Rockchip
# RK3326 (board R36S-V12, e.g. XRetro Engine XRE3326W). Runs in WSL on the maintainer's
# PC. Builds files only: never touches a card, the console or anything online.
#
#   NZ_PRIVATE_WORDS_DIR=/path/to/word-lists bash ports/r36s-rk3326/make-release-rk3326.sh
# Set NZ_STANDALONE_LOADER_DIR to include support for an entirely blank card.
#
# Steps: the Deck program (arm64) -> the public system (no owner SSH key) -> privacy scan
# -> the card files -> zip. The kernel + board file are the ones in the build folder
# (tools/build-kernel-and-system.sh in the device lab builds them from patches 0001-0003).
# Result: dist/NZEUS-Deck-<version>-R36S-RK3326.zip (not in git), with:
#   install-new-card.bat, install.bat              what people double-click
#   card/boot/nzeus/Image, rk3326-r36s-v12.dtb, VERSION, card/boot/extlinux/extlinux.conf
#   card/system.img.gz (the system, ext4), card/data.img.gz (16 MiB ext4 "nzgrow")
#   card/standalone/ (optional source-built bootloader and populated FAT boot partition)
#   more/bootloader-source.tar.gz (included with the optional standalone bootloader)
#   card/loader-only/boot.ini, boot-empty.img.gz   for a console whose original card is gone:
#       the installer borrows the start-up loader of a card that starts the console (e.g.
#       ArkOS4Clone, whose loader runs boot.ini) and uses this empty boot partition
#   card/SHA256SUMS (of the UNPACKED files: the installer checks the card against them)
#   more/installer/ (NzeusRk3326.psm1, gui-new-card.ps1 = the installer window,
#       new-card.ps1 = the same in a text window, install.ps1, gui/ = logo + font)
# A standalone installation uses the packaged loader and boot partition. The alternate
# paths take startup files from a working card.
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
P=$R/ports/r36s-rk3326
WORK=${NZ_ROOTFS_WORK:-/home/nzeus/nzeus-rootfs-rk3326}
: "${NZ_PRIVATE_WORDS_DIR:?set NZ_PRIVATE_WORDS_DIR: a release is never made without the privacy scan}"
LOADER=${NZ_STANDALONE_LOADER_DIR:-}
if [ -n "$LOADER" ] && { [ ! -s "$LOADER/u-boot-rockchip.bin" ] || [ ! -s "$LOADER/bootloader-source.tar.gz" ]; }; then
    echo 'The standalone loader directory must contain u-boot-rockchip.bin and bootloader-source.tar.gz.' >&2
    exit 1
fi
git -C "$R" diff --quiet HEAD || { echo "STOP: the repo has uncommitted changes - a release must match a commit"; exit 1; }
VER=$(git -C "$R" describe --always --tags)
NAME=NZEUS-Deck-$VER-R36S-RK3326
OUT=$R/dist/$NAME
echo "== $NAME ($(date +%T))"

echo "1/5 NZEUS Deck program (arm64)"
(cd "$R" && NZ_ARCH=arm64 bash scripts/build_nzeus_modern.sh > /tmp/rk-release-deck.log 2>&1) || { tail -20 /tmp/rk-release-deck.log; exit 1; }

echo "2/5 the public system (no owner SSH key)"
# (NZ_APPSTORE_UNTESTED=1: a test release whose App Store list has fewer than 10
# programs tried on a console; apply-overlay.sh refuses that otherwise)
NZ_NO_AUTHORIZED_KEYS=1 sudo -n env NZ_NO_AUTHORIZED_KEYS=1 NZ_APPSTORE_UNTESTED="${NZ_APPSTORE_UNTESTED:-0}" bash "$P/rootfs/debian/build-debian.sh" "$WORK" --reuse \
    > /tmp/rk-release-system.log 2>&1 || { tail -20 /tmp/rk-release-system.log; exit 1; }
grep -q BUILD_COMPLETE /tmp/rk-release-system.log
# the manifest the build writes into the repo must not leave the repo "changed"
git -C "$R" checkout -- "$P/rootfs/debian/manifest/debian-rootfs-manifest.txt" 2>/dev/null || true
sudo -n test ! -e "$WORK/rootfs/root/.ssh/authorized_keys" || { echo "STOP: the public system has an SSH key"; exit 1; }

echo "3/5 privacy scan"
sudo -n env NZ_PRIVATE_WORDS_DIR="$NZ_PRIVATE_WORDS_DIR" bash "$R/ports/r36s-hichip/rootfs/debian/privacy-scan-image.sh" "$WORK/rootfs" \
    > /tmp/rk-release-privacy.log 2>&1 || { cat /tmp/rk-release-privacy.log; echo "STOP: the privacy scan found something"; exit 1; }
tail -1 /tmp/rk-release-privacy.log

echo "4/5 the card files"
rm -rf --one-file-system "$OUT" && mkdir -p "$OUT/card/boot/nzeus" "$OUT/card/boot/extlinux" "$OUT/more/installer"
B=$WORK/out/boot
(cd "$B" && sha256sum -c --quiet SHA256SUMS)
cp "$B/Image" "$B/rk3326-r36s-v12.dtb" "$OUT/card/boot/nzeus/"
echo "$VER" > "$OUT/card/boot/nzeus/VERSION"
# the boot menu: the build's, with the kernel + board file in /nzeus/ (the console's own
# /Image stays for its own system, kept as extlinux.conf.arkos by the installer)
sed -e 's#^  LINUX /Image$#  LINUX /nzeus/Image#' -e 's#^  FDT /rk3326-r36s-v12.dtb$#  FDT /nzeus/rk3326-r36s-v12.dtb#' \
    "$B/extlinux/extlinux.conf" > "$OUT/card/boot/extlinux/extlinux.conf"
grep -qx '  LINUX /nzeus/Image' "$OUT/card/boot/extlinux/extlinux.conf"
grep -qx '  FDT /nzeus/rk3326-r36s-v12.dtb' "$OUT/card/boot/extlinux/extlinux.conf"
grep -q 'root=/dev/mmcblk0p2 ro ' "$OUT/card/boot/extlinux/extlinux.conf"
# For a card made WITHOUT the original card (installer "loader-only"): the borrowed loader
# (ArkOS4Clone's U-Boot, lcdyk0517/Clone-u-boot) runs boot.ini from partition 1. A text
# boot.ini must start with "odroidgoa-uboot-config" (its cmd/source.c). Same kernel, board
# file and kernel command line as extlinux.conf (taken from it, so the two never differ);
# load addresses as in ArkOS4Clone's own boot.ini files.
mkdir -p "$OUT/card/loader-only"
APPEND=$(sed -n 's/^  APPEND //p' "$OUT/card/boot/extlinux/extlinux.conf")
test -n "$APPEND"
cat > "$OUT/card/loader-only/boot.ini" <<EOF
odroidgoa-uboot-config

# NZEUS Deck $VER (R36S with a Rockchip RK3326): this card was made without the
# console's original card. The start-up loader is another system's (e.g. ArkOS4Clone);
# it runs this file. install.bat replaces it with the new one on every update.
setenv bootargs "$APPEND"
setenv loadaddr "0x02000000"
setenv dtb_loadaddr "0x01f00000"
load mmc 1:1 \${loadaddr} nzeus/Image
load mmc 1:1 \${dtb_loadaddr} nzeus/rk3326-r36s-v12.dtb
booti \${loadaddr} - \${dtb_loadaddr}
EOF
head -1 "$OUT/card/loader-only/boot.ini" | grep -qx 'odroidgoa-uboot-config'
grep -qxF "setenv bootargs \"$APPEND\"" "$OUT/card/loader-only/boot.ini"
# the system and a small data area the console makes new over the whole partition on its first start (nzeus-datamount)
TMPI=$(mktemp -d /tmp/rk-release.XXXXXX)
sudo -n cp --sparse=always "$WORK/out/rootfs.ext4" "$TMPI/system.img"; sudo -n chown "$(id -u)" "$TMPI/system.img"
sudo -n e2fsck -fn "$TMPI/system.img" > /dev/null
test "$(sudo -n e2label "$TMPI/system.img")" = nzroot
test $(( $(stat -c %s "$TMPI/system.img") % 512 )) = 0
test "$(stat -c %s "$TMPI/system.img")" -le $((16777216 * 512))
truncate -s 16M "$TMPI/data.img"
mke2fs -q -t ext4 -b 4096 -L nzgrow "$TMPI/data.img"
e2fsck -fn "$TMPI/data.img" > /dev/null
# the empty boot partition for a loader-only card: exactly partition 1's size (500 MiB), FAT32
truncate -s $((1024000 * 512)) "$TMPI/boot-empty.img"
mkfs.fat -F 32 -n NZEUS_BOOT -i 4e5a4555 "$TMPI/boot-empty.img" > /dev/null
fsck.fat -n "$TMPI/boot-empty.img" > /dev/null
(cd "$TMPI" && sha256sum system.img data.img | sed 's#  #  card/#') > "$OUT/card/SHA256SUMS"
(cd "$TMPI" && sha256sum boot-empty.img | sed 's#  #  card/loader-only/#') >> "$OUT/card/SHA256SUMS"
(cd "$OUT/card" && sha256sum boot/nzeus/Image boot/nzeus/rk3326-r36s-v12.dtb boot/nzeus/VERSION boot/extlinux/extlinux.conf loader-only/boot.ini | sed 's#  #  card/#') >> "$OUT/card/SHA256SUMS"
gzip -6 -c "$TMPI/system.img" > "$OUT/card/system.img.gz"
gzip -9 -c "$TMPI/data.img" > "$OUT/card/data.img.gz"
gzip -9 -c "$TMPI/boot-empty.img" > "$OUT/card/loader-only/boot-empty.img.gz"
rm -rf --one-file-system "$TMPI"
if [ -n "$LOADER" ]; then
    bash "$P/stage-standalone-card.sh" "$OUT/card" "$LOADER"
    cp "$LOADER/bootloader-source.tar.gz" "$OUT/more/"
fi
cp "$P/installer/install-new-card.bat" "$P/installer/install.bat" "$OUT/"
cp "$P/installer/NzeusRk3326.psm1" "$P/installer/new-card.ps1" "$P/installer/gui-new-card.ps1" "$P/installer/install.ps1" "$OUT/more/installer/"
# the installer window's look: the approved NZEUS LAB bolt + wordmark, JetBrains Mono (+ its OFL licence)
mkdir -p "$OUT/more/installer/gui/fonts"
cp "$P/installer/gui/nzeus-lab-symbol.png" "$P/installer/gui/nzeus-lab-wordmark.png" "$OUT/more/installer/gui/"
cp "$P/installer/gui/fonts/JetBrainsMono-Regular.ttf" "$P/installer/gui/fonts/JetBrainsMono-Medium.ttf" "$P/installer/gui/fonts/OFL.txt" "$OUT/more/installer/gui/fonts/"
cmp "$P/installer/gui/nzeus-lab-symbol.png" "$R/apps/bootlogo/nzeus-lab-symbol.png"       # (the approved files, byte for byte)
cmp "$P/installer/gui/nzeus-lab-wordmark.png" "$R/apps/bootlogo/nzeus-lab-wordmark.png"
cp "$R/LICENSE" "$OUT/" 2>/dev/null || true

echo "5/5 zip ($(date +%T))"
rm -f "$R/dist/$NAME.zip"
python3 - "$R/dist" "$NAME" <<'PY'
import os, sys, zipfile
dist, name = sys.argv[1], sys.argv[2]
top = os.path.join(dist, name)
with zipfile.ZipFile(os.path.join(dist, name + '.zip'), 'w') as z:
    for d, _, files in os.walk(top):
        for f in sorted(files):
            p = os.path.join(d, f)
            arc = os.path.relpath(p, dist).replace(os.sep, '/')
            # the .gz are packed already: stored as they are
            z.write(p, arc, zipfile.ZIP_STORED if f.endswith('.gz') else zipfile.ZIP_DEFLATED)
PY
(cd "$R/dist" && sha256sum "$NAME.zip" > "$NAME.zip.sha256")
ls -la "$R/dist/$NAME.zip"
echo "== done: dist/$NAME.zip ($(date +%T)). Nothing was written to any card."
