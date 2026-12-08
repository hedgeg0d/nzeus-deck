#!/bin/sh
# apply-overlay.sh ROOT_DIR [debian]
# Put the NZEUS pieces into a root folder on the PC (never a card, never the
# console). Used by build-debian.sh and by tests on a fake root folder.
#
# R36S with a Rockchip RK3326 (64-bit ARM). Adapted from ports/r36s-hichip.
#   overlay/                         -> ROOT (modes set here, owner = whoever runs it;
#                                       build-debian.sh runs as root)
#   ../../usbnet/usbnet-*.sh         -> /usr/local/lib/nzeus/usbnet/ (unchanged copies)
#   ../../../../core/deck-modern/ (required-files.txt)
#                                    -> /usr/local/lib/nzeus/deck-bin/ (+ SHA256SUMS)
#   ../../../../core/deck-modern/bt/nzeus-bt-arm64
#                                    -> /usr/local/lib/nzeus/deck-bin/nzeus-bt.bin (sha256 checked)
#   (no static Dropbear: Debian's own arm64 dropbear-bin + openssh-client's scp;
#    no HiChip USB register tools: another USB controller)
#   ../../../r36s-hichip/usbhost/udhcpc.script
#                                    -> /usr/local/lib/nzeus/usbhost/udhcpc.script (Wi-Fi DHCP)
#   ../../usbhost/nz-cdeject-arm64   -> /usr/local/sbin/nz-cdeject (sha256 checked;
#                                       the Wi-Fi + Bluetooth dongle's "driver CD" eject)
#   ../../../../core/deck-modern/python-examples/*.py
#                                    -> /usr/local/lib/nzeus/python-examples/ (the Python app's examples)
#   emoji pack (tools/make_emoji.py) -> /usr/local/lib/nzeus/emoji/ (skipped with a warning if
#                                       not made; nzeus-deck links NZ_DIR/emoji to it)
#   ../../../../apps/bootlogo/xgame-logo.bmp
#                                    -> /usr/local/share/nzeus/splash.bmp (start-up picture)
#   nzeus-modern (static)            -> /usr/local/bin/nzeus-modern
#   /etc/nzeus-rootfs-release        (the RAM system checks NZEUS_ROOTFS_LAYOUT=1)
#   NZ_AUTHORIZED_KEYS=FILE          -> /root/.ssh/authorized_keys (public keys only;
#                                       a file with a private key is refused)
#
# Environment: NZ_MODERN_BIN (default apps/frontend-modern/arm64/nzeus-modern,
# made by NZ_ARCH=arm64 bash scripts/build_nzeus_modern.sh), NZ_AUTHORIZED_KEYS,
# NZ_EMOJI_DIR (default core/deck-modern/build/emoji, made by tools/make_emoji.py).
# POSIX sh (dash). Exit 1 on any problem.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../../.." && pwd)
OVL=$HERE/overlay
ROOT=${1:?usage: apply-overlay.sh ROOT_DIR [debian]}
FLAVOUR=${2:-debian}
CR=$(printf '\r')

die() { echo "apply-overlay: $*" >&2; exit 1; }
case "$FLAVOUR" in debian) ;; *) die "flavour must be debian (this port has no Buildroot system)" ;; esac
test -d "$ROOT" || die "$ROOT is not a folder"
case "$(cd "$ROOT" && pwd)" in /) die "refusing to write into / of this PC" ;; esac

# put SRC DEST MODE: copy one file, refusing Windows line ends in text files
put() {
    test -f "$1" || die "missing $1"
    if ! is_binary "$1" && grep -q "$CR" "$1"; then
        die "$1 has Windows (CRLF) line ends - scripts would not run"
    fi
    mkdir -p "$(dirname "$2")"
    rm -f "$2"                      # replace links/old files, never write through a link
    cp "$1" "$2"
    chmod "$3" "$2"
}
is_binary() { test "$(head -c 4 "$1" | tail -c 3)" = ELF; }

count=0
for f in $(cd "$OVL" && find . -type f | sed 's|^\./||' | sort); do
    case "$f" in
        etc/init.d/*|usr/local/sbin/*|usr/local/bin/*) mode=755 ;;
        *) mode=644 ;;
    esac
    put "$OVL/$f" "$ROOT/$f" "$mode"
    count=$((count + 1))
done
# The bring-up flags are off for release (card 15): a reused build root still
# has them from earlier builds, and copying the overlay never deletes a file.
rm -f "$ROOT/etc/nzeus/diag-at-boot" "$ROOT/etc/nzeus/testlog-at-boot" "$ROOT/etc/nzeus/offtest-at-boot"
echo "apply-overlay: $count overlay files ($FLAVOUR)"

# USB network helpers (configfs gadgets: they find this console's USB controller
# themselves; see ports/r36s-rk3326/usbnet)
for s in usbnet-up.sh usbnet-down.sh usbnet-confirm.sh; do
    put "$REPO/ports/r36s-rk3326/usbnet/$s" "$ROOT/usr/local/lib/nzeus/usbnet/$s" 755
done

# Wi-Fi + Bluetooth dongle (LB-Link BL-WN650BT, RTL8821CU), same helpers as the
# HiChip: the DHCP script the Deck's nzeus-net-up.sh uses, and nz-cdeject built
# for arm64 from the same nz-cdeject.c (ports/r36s-rk3326/usbhost/build-nz-cdeject.sh)
put "$REPO/ports/r36s-hichip/usbhost/udhcpc.script" "$ROOT/usr/local/lib/nzeus/usbhost/udhcpc.script" 755
UHDIR=$REPO/ports/r36s-rk3326/usbhost
want=$(awk '$2 == "nz-cdeject-arm64" { print $1 }' "$UHDIR/SHA256SUMS")
got=$(sha256sum "$UHDIR/nz-cdeject-arm64" | cut -d' ' -f1)
test -n "$want" && test "$want" = "$got" || die "nz-cdeject-arm64 does not match ports/r36s-rk3326/usbhost/SHA256SUMS"
put "$UHDIR/nz-cdeject-arm64" "$ROOT/usr/local/sbin/nz-cdeject" 755

# NZEUS Deck's helper programs for the SD Debian (core/deck-modern/README.md):
# the Deck runs NZ_DIR/bin/<helper>; nzeus-deck links that folder to here.
DMDIR=$REPO/core/deck-modern
DB=$ROOT/usr/local/lib/nzeus/deck-bin
# Reused build roots may still contain the removed stock-era access stub.
# This exact obsolete path is owned by NZEUS; leave unrelated local tools alone.
rm -f "$DB/nzeus-claude-access.sh"
# Explicit inventory: missing helpers must not silently produce a partial image.
test -s "$DMDIR/required-files.txt" || die "missing Deck helper inventory"
while read -r f; do
    case "$f" in ''|.*|*/*|*[!A-Za-z0-9._-]*) die "bad Deck helper name: $f" ;; esac
    put "$DMDIR/$f" "$DB/$f" 755
done < "$DMDIR/required-files.txt"
(
    cd "$DB"
    while read -r f; do sha256sum "$f"; done < "$DMDIR/required-files.txt"
) > "$DB/SHA256SUMS"
# nzeus-bt, the Bluetooth program (static arm64: NZBT_ARCH=arm64 core/deck-modern/bt/build.sh);
# the deck-bin/nzeus-bt wrapper runs it. Checked against its SHA256SUMS-arm64.
BTDIR=$DMDIR/bt
want=$(awk '$2 == "nzeus-bt-arm64" { print $1 }' "$BTDIR/SHA256SUMS-arm64")
got=$(sha256sum "$BTDIR/nzeus-bt-arm64" | cut -d' ' -f1)
test -n "$want" && test "$want" = "$got" || die "nzeus-bt-arm64 does not match core/deck-modern/bt/SHA256SUMS-arm64"
put "$BTDIR/nzeus-bt-arm64" "$DB/nzeus-bt.bin" 755

# The Python app's examples (app_python.c: /usr/local/lib/nzeus/python-examples)
n=0
for f in "$DMDIR"/python-examples/*.py; do
    test -f "$f" || continue
    put "$f" "$ROOT/usr/local/lib/nzeus/python-examples/${f##*/}" 644
    n=$((n + 1))
done
test "$n" -gt 0 || die "no Python examples in $DMDIR/python-examples"

# Emoji pictures for text (WhatsApp...): made on the PC by tools/make_emoji.py
# (Twemoji, CC-BY 4.0 - LICENSE.txt goes with them). Binary pictures: copied
# as they are (no line-end check). nzeus-deck links NZ_DIR/emoji here.
EM=${NZ_EMOJI_DIR:-$DMDIR/build/emoji}
if test -s "$EM/index.txt" && test -f "$EM/LICENSE.txt"; then
    ED=$ROOT/usr/local/lib/nzeus/emoji
    rm -rf "$ED" && mkdir -p "$ED"
    for f in "$EM"/*; do
        case "${f##*/}" in
            *.bin|index.txt|LICENSE.txt) cp "$f" "$ED/" && chmod 644 "$ED/${f##*/}" || die "cannot copy $f" ;;
        esac
    done
    echo "apply-overlay: emoji: $(ls "$ED" | grep -c '\.bin$') pictures"
else
    echo "apply-overlay: WARNING no emoji pack in $EM (python tools/make_emoji.py): text shows no emoji pictures"
fi

# Icon packs for Settings > Look (iconpack.c: /usr/local/lib/nzeus/icons), the
# same as the HiChip's apply-overlay.sh. PNG pictures: copied as they are
# (not put(): a PNG's header has a CR byte).
ICONS=$DMDIR/icons
if test -d "$ICONS"; then
    n=0
    for f in "$ICONS"/*/*/*.png; do
        test -f "$f" || continue
        to=$ROOT/usr/local/lib/nzeus/icons/${f#"$ICONS"/}
        mkdir -p "$(dirname "$to")"
        rm -f "$to"
        cp "$f" "$to" && chmod 644 "$to" || die "cannot copy $f"
        n=$((n + 1))
    done
    echo "apply-overlay: icon packs: $n pictures"
fi

# The NZEUS start-up picture: the same file the HiChip console shows at power-on
# (apps/bootlogo/xgame-logo.bmp: 640x480, 32-bit, top row first = exactly this
# screen's own pixel layout). nzeus-splash copies its pixels onto the screen.
# Binary: copied as it is (it may contain CR bytes).
LOGO=$REPO/apps/bootlogo/xgame-logo.bmp
test "$(wc -c < "$LOGO")" = 1228854 || die "$LOGO is not the 640x480 32-bit start-up picture"
mkdir -p "$ROOT/usr/local/share/nzeus"
cp "$LOGO" "$ROOT/usr/local/share/nzeus/splash.bmp" && chmod 644 "$ROOT/usr/local/share/nzeus/splash.bmp" || die "cannot copy $LOGO"

# NZEUS Deck (static arm64: NZ_ARCH=arm64 bash scripts/build_nzeus_modern.sh)
MB=${NZ_MODERN_BIN:-$REPO/apps/frontend-modern/arm64/nzeus-modern}
test -f "$MB" || die "no nzeus-modern binary ($MB): run NZ_ARCH=arm64 bash scripts/build_nzeus_modern.sh"
is_binary "$MB" || die "$MB is not a program (ELF)"
case "$(od -An -tx1 -j18 -N2 "$MB" | tr -d ' ')" in
    b700) ;;                                            # e_machine 183 = AArch64
    *) die "$MB is not a 64-bit ARM program" ;;
esac
put "$MB" "$ROOT/usr/local/bin/nzeus-modern" 755

# folders the scripts expect
mkdir -p "$ROOT/data" "$ROOT/mnt/stock" "$ROOT/root" "$ROOT/etc/nzeus"
chmod 755 "$ROOT/data" "$ROOT/mnt/stock"
chmod 700 "$ROOT/root"

# SSH public keys from a file on the PC (never committed). Public keys only.
if test "${NZ_NO_AUTHORIZED_KEYS:-0}" = 1; then
    # A generic fresh-card image must not inherit the builder's root access.
    rm -f "$ROOT/root/.ssh/authorized_keys"
    echo "apply-overlay: generic image: no owner SSH key (SSH stays off)"
elif test -n "${NZ_AUTHORIZED_KEYS:-}"; then
    k=$NZ_AUTHORIZED_KEYS
    test -f "$k" || die "NZ_AUTHORIZED_KEYS=$k is not a file"
    grep -q 'PRIVATE KEY' "$k" && die "$k contains a PRIVATE key - give the .pub file instead"
    if grep -v '^[[:space:]]*#' "$k" | grep -v '^[[:space:]]*$' |
        grep -q -v -E '^(ssh-ed25519|ecdsa-sha2-nistp(256|384|521)|ssh-rsa) [A-Za-z0-9+/=]+( .*)?$'; then
        die "$k has lines that are not ssh-ed25519 / ecdsa / ssh-rsa public keys"
    fi
    grep -q -E '^(ssh-ed25519|ecdsa-sha2-|ssh-rsa) ' "$k" || die "$k has no public key line"
    mkdir -p "$ROOT/root/.ssh"
    chmod 700 "$ROOT/root/.ssh"
    put "$k" "$ROOT/root/.ssh/authorized_keys" 600
    echo "apply-overlay: $(grep -c -E '^(ssh-|ecdsa-)' "$k") SSH public key(s) installed for root"
else
    echo "apply-overlay: no NZ_AUTHORIZED_KEYS: SSH stays off until /root/.ssh/authorized_keys exists"
fi

# The App Store, as on the HiChip (its apply-overlay.sh), but with the 64-bit ARM
# list: core/deck-modern/appstore/catalog-arm64.tsv (made on the PC by
# tools/appstore/build_catalog.py --arch arm64) -> /usr/local/lib/nzeus/appstore/catalog.tsv,
# the path the Deck reads (apps/nzeus-gui/appstore.c). The HiChip's mipsel list is
# refused: its first line must say arch=arm64. A release needs at least 10 programs
# tried on a console (column 4 = T); NZ_APPSTORE_UNTESTED=1 allows fewer (test images).
# nzeus-apps.tsv (NZEUS apps, one row per processor type: the helper and the Deck
# take the arm64 rows). image-packages.txt = the packages already in this image:
# nzeus-apps.sh never removes those. The packages must be installed first.
CAT=${NZ_CATALOG:-$REPO/core/deck-modern/appstore/catalog-arm64.tsv}
test -f "$CAT" || die "no App Store list $CAT (make it with tools/appstore/build_catalog.py --arch arm64)"
head -n 1 "$CAT" | grep -q '^#nzeus-appstore 1 .*arch=arm64' || die "$CAT is not a 64-bit ARM App Store list (its first line must say arch=arm64)"
tested=$(awk -F '\t' 'NR > 1 && $4 == "T" { n++ } END { print n + 0 }' "$CAT")
if test "$tested" -lt 10 && test "${NZ_APPSTORE_UNTESTED:-0}" != 1; then
    die "the App Store list has $tested Tested programs; a release needs at least 10 (try them on the console, add them to the tested list, rebuild the list). For a test image, set NZ_APPSTORE_UNTESTED=1"
fi
test "$tested" -ge 10 || echo "apply-overlay: WARNING: test image: the App Store list has only $tested Tested programs (NZ_APPSTORE_UNTESTED=1)"
NZAPPS=${NZ_NZAPPS:-$REPO/core/deck-modern/appstore/nzeus-apps.tsv}
test -f "$NZAPPS" || die "missing $NZAPPS"
head -n 1 "$NZAPPS" | grep -Eq '^#nzeus-apps 2$' || die "$NZAPPS is not a list of NZEUS apps per processor type (first line must be #nzeus-apps 2)"
ST=$ROOT/var/lib/dpkg/status
test -s "$ST" || die "no Debian package list $ST (the packages must be installed first)"
AS=$ROOT/usr/local/lib/nzeus/appstore
put "$CAT" "$AS/catalog.tsv" 644
put "$NZAPPS" "$AS/nzeus-apps.tsv" 644
# one name per installed package: its Status line ends "ok installed"
awk '/^Package: / { p = $2 }
     /^Status: /  { s = $0 }
     /^$/         { if (p != "" && s ~ / ok installed$/) print p; p = ""; s = "" }
     END          { if (p != "" && s ~ / ok installed$/) print p }' "$ST" |
    LC_ALL=C sort -u > "$AS/image-packages.txt"
test -s "$AS/image-packages.txt" || die "no installed packages found in $ST"
chmod 644 "$AS/image-packages.txt"
echo "apply-overlay: App Store: $(($(wc -l < "$CAT") - 1)) arm64 programs listed, $(wc -l < "$AS/image-packages.txt") packages in the image"

# identity file checked by the RAM system before switch_root (PLAN.md "Boot flow")
{
    echo "NZEUS_ROOTFS=1"
    echo "NZEUS_ROOTFS_LAYOUT=1"
    echo "NZEUS_ROOTFS_FLAVOUR=$FLAVOUR"
    echo "NZEUS_ROOTFS_BUILT=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
} > "$ROOT/etc/nzeus-rootfs-release"
chmod 644 "$ROOT/etc/nzeus-rootfs-release"
echo "apply-overlay: done ($ROOT)"
