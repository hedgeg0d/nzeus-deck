#!/bin/bash
# test-appstore-pc.sh - PC test of the App Store step in apply-overlay.sh (RK3326):
#   - the 64-bit ARM list (catalog-arm64.tsv) goes in as /usr/local/lib/nzeus/appstore/catalog.tsv
#   - the HiChip's mipsel list (no arch=arm64 on its first line) is refused
#   - fewer than 10 Tested programs: refused for a release, allowed with NZ_APPSTORE_UNTESTED=1
#   - nzeus-apps.tsv (version 2, per processor type) and image-packages.txt go in
#   - no package list in the image: refused
#   - the Deck and nzeus-apps.sh pick the arm64 rows of nzeus-apps.tsv
# Fake root folders in /tmp only. Proves the PC side, not installing on the console.
#   bash ports/r36s-rk3326/rootfs/debian/test-appstore-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../../.." && pwd)
AO=$HERE/apply-overlay.sh
CATA=$REPO/core/deck-modern/appstore/catalog-arm64.tsv
CATM=$REPO/core/deck-modern/appstore/catalog.tsv
NZA=$REPO/core/deck-modern/appstore/nzeus-apps.tsv
BIN=$REPO/apps/frontend-modern/arm64/nzeus-modern
T=$(mktemp -d /tmp/nzeus-rk-appstore.XXXXXX)
trap 'rm -rf "$T"' EXIT
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

# fakeroot NAME: an empty root with a small dpkg package list
fakeroot() {
    mkdir -p "$T/$1/var/lib/dpkg"
    printf 'Package: bash\nStatus: install ok installed\n\nPackage: nano\nStatus: deinstall ok config-files\n\nPackage: python3\nStatus: install ok installed\n' \
        > "$T/$1/var/lib/dpkg/status"
}
overlay() {   # overlay ROOTNAME [VAR=value ...]: run apply-overlay, keep its output and rc
    local r=$1; shift
    env "$@" NZ_MODERN_BIN="$BIN" sh "$AO" "$T/$r" > "$T/$r.log" 2>&1
    echo $? > "$T/$r.rc"
}
AS() { echo "$T/$1/usr/local/lib/nzeus/appstore"; }

ok "the arm64 list exists and says arch=arm64" "head -n 1 '$CATA' | grep -q '^#nzeus-appstore 1 .*arch=arm64'"

# 1) a test image (no programs tried on the console yet): allowed with NZ_APPSTORE_UNTESTED=1
fakeroot good
overlay good NZ_APPSTORE_UNTESTED=1
ok "test image: apply-overlay runs to the end" "test \$(cat '$T/good.rc') = 0 && grep -q 'apply-overlay: done' '$T/good.log'"
ok "the arm64 list is the store's catalog.tsv, byte for byte" "cmp -s '$CATA' '$(AS good)/catalog.tsv'"
ok "catalog.tsv is readable by everyone (644)" "test \$(stat -c %a '$(AS good)/catalog.tsv') = 644"
ok "nzeus-apps.tsv went in unchanged" "cmp -s '$NZA' '$(AS good)/nzeus-apps.tsv'"
ok "image-packages.txt = the installed packages only" "test \"\$(cat '$(AS good)/image-packages.txt' | tr '\n' ' ')\" = 'bash python3 '"
ok "it says how many arm64 programs" "grep -q 'App Store: [0-9]* arm64 programs listed' '$T/good.log'"
ok "it warns that this is a test image" "grep -q 'WARNING: test image' '$T/good.log'"

# 2) a release (no NZ_APPSTORE_UNTESTED) with fewer than 10 Tested programs: refused
fakeroot rel
overlay rel
ok "release with < 10 Tested programs: refused" "test \$(cat '$T/rel.rc') != 0 && grep -q 'a release needs at least 10' '$T/rel.log'"

# ... and allowed once 10 are marked Tested (a copy of the list with 10 rows set to T)
awk -F '\t' 'BEGIN { OFS = "\t" } NR > 1 && n < 10 { $4 = "T"; n++ } { print }' "$CATA" > "$T/cat10.tsv"
fakeroot rel10
overlay rel10 NZ_CATALOG="$T/cat10.tsv"
ok "release with 10 Tested programs: allowed, no warning" "test \$(cat '$T/rel10.rc') = 0 && ! grep -q 'WARNING: test image' '$T/rel10.log'"

# 3) the HiChip's mipsel list: refused even for a test image
fakeroot mips
overlay mips NZ_APPSTORE_UNTESTED=1 NZ_CATALOG="$CATM"
ok "the mipsel list is refused (not arch=arm64)" "test \$(cat '$T/mips.rc') != 0 && grep -q 'not a 64-bit ARM App Store list' '$T/mips.log'"
ok "... and nothing of the store was installed" "! test -e '$(AS mips)/catalog.tsv'"

# 4) an old nzeus-apps.tsv (version 1, no processor column): refused
sed '1s/.*/#nzeus-apps 1/' "$NZA" > "$T/nza1.tsv"
fakeroot old
overlay old NZ_APPSTORE_UNTESTED=1 NZ_NZAPPS="$T/nza1.tsv"
ok "nzeus-apps.tsv version 1: refused" "test \$(cat '$T/old.rc') != 0 && grep -q 'per processor type' '$T/old.log'"

# 5) no package list in the image: refused
mkdir -p "$T/nodpkg"
overlay nodpkg NZ_APPSTORE_UNTESTED=1
ok "no dpkg package list: refused" "test \$(cat '$T/nodpkg.rc') != 0 && grep -q 'no Debian package list' '$T/nodpkg.log'"

# 6) the console side picks the arm64 rows
# (no arm64 rows yet: Retro Games is not built for this console; the mipsel rows
# are skipped here by the Deck (appstore.c) and nzeus-apps.sh)
ok "every nzeus-apps.tsv row names a processor type (mipsel, arm64 or all)" "! awk -F '\t' 'NR > 1 && \$2 !~ /^(mipsel|arm64|all)\$/' '$NZA' | grep -q ."
ok "nzeus-apps.sh maps aarch64/arm64 to arm64" "grep -q 'aarch64|arm64) ARCH=arm64' '$REPO/core/deck-modern/nzeus-apps.sh'"

echo "rk3326 appstore: $pass passed, $fail failed"
test "$fail" = 0
