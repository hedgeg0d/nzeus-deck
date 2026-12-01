#!/bin/bash
# check-newcard-linux.sh OUT_DIR [loader-only] - Linux's view of the card image that
# test-installer-rk3326-fullsize.ps1 wrote (OUT_DIR/newcard.img), then the console's
# first start simulated: nzeus-datamount makes the data area new over its partition.
# Read-only on the card image except the data area copy it makes new. Needs sudo (loop).
set -u
OUT=${1:?usage: check-newcard-linux.sh OUT_DIR}
HERE=$(cd "$(dirname "$0")" && pwd)
DM=$HERE/../../rootfs/debian/overlay/usr/local/sbin/nzeus-datamount
I=$OUT/newcard.img
REL=$(ls -d "$OUT"/rel/*/ | head -1)
pass=0; fail=0
ok() { if bash -c "$2" > /dev/null 2>&1; then pass=$((pass + 1)); echo "PASS  $1"; else fail=$((fail + 1)); echo "FAIL  $1"; fi; }
L=""
cleanup() { for l in $L; do sudo -n losetup -d "$l" 2>/dev/null; done; sudo -n umount /tmp/nc-p1 2>/dev/null; }
trap cleanup EXIT

ok "GPT: sgdisk finds no problems" "sudo -n sgdisk -v '$I' | grep -q 'No problems found'"
ok "GPT: boot 32768+500M (bootable), root 1056768+8G, nzdata to the end" \
   "sudo -n sgdisk -p '$I' | grep -Eq '^ +1 +32768 +1056767 .*boot\$' && sudo -n sgdisk -p '$I' | grep -Eq '^ +2 +1056768 +17833983 .*root\$' && sudo -n sgdisk -p '$I' | grep -Eq '^ +3 +17833984 .*nzdata\$' && sudo -n sgdisk -A 1:show '$I' | grep -q 'legacy BIOS bootable'"
# p1 = the console's boot partition (the boot files are added by Windows later, checked by the .ps1)
P1=$(sudo -n losetup -r -f --show -o $((32768*512)) --sizelimit $((1024000*512)) "$I"); L="$L $P1"
mkdir -p /tmp/nc-p1; sudo -n mount -o ro "$P1" /tmp/nc-p1
if [ "${2:-}" = loader-only ]; then
    # (made with test-installer-rk3326-fullsize.ps1 -LoaderOnly: the release's empty boot partition)
    ok "p1: the release's empty FAT32 boot partition (NZEUS_BOOT), clean" "test -z \"\$(ls -A /tmp/nc-p1)\" && sudo -n fsck.fat -n $P1 && test \"\$(sudo -n blkid -o value -s LABEL $P1)\" = NZEUS_BOOT"
    sudo -n umount /tmp/nc-p1
    # what Windows then copies in (OUT_DIR/bootroot), tried on a COPY of p1
    T1=$(mktemp -d /tmp/nc-p1copy.XXXXXX)
    dd if="$I" of="$T1/p1.img" bs=1M skip=16 count=500 status=none
    PC=$(sudo -n losetup -f --show "$T1/p1.img"); L="$L $PC"
    mkdir -p "$T1/m"; sudo -n mount "$PC" "$T1/m"
    sudo -n cp -r "$OUT/bootroot/." "$T1/m/"; sudo -n umount "$T1/m"
    ok "p1 + boot files: fits, still a clean FAT" "sudo -n fsck.fat -n $PC"
    ok "p1 + boot files: boot.ini at the root, NZEUS kernel + board file" "sudo -n mount -o ro $PC '$T1/m' && head -1 '$T1/m/boot.ini' | grep -qx odroidgoa-uboot-config && test -s '$T1/m/nzeus/Image' && test -s '$T1/m/nzeus/rk3326-r36s-v12.dtb'; r=\$?; sudo -n umount '$T1/m'; exit \$r"
    sudo -n losetup -d "$PC"; L=${L/ $PC/}
    case "$T1" in /tmp/nc-p1copy.?*) rm -rf --one-file-system -- "$T1" ;; esac
else
    ok "p1: the console's boot files (Image, logo, battery pictures, extlinux)" "test -f /tmp/nc-p1/logo.bmp && test -f /tmp/nc-p1/battery_0.bmp && test -f /tmp/nc-p1/extlinux/extlinux.conf"
    sudo -n umount /tmp/nc-p1
fi
# p2 = the release's system, byte for byte, and a clean ext4
P2=$(sudo -n losetup -r -f --show -o $((1056768*512)) --sizelimit $((16777216*512)) "$I"); L="$L $P2"
want=$(grep '  card/system.img$' "$REL/card/SHA256SUMS" | cut -d' ' -f1)
n=$(gzip -dc "$REL/card/system.img.gz" | wc -c)
ok "p2: the release's system, byte for byte" "test \"\$(sudo -n head -c $n $P2 | sha256sum | cut -d' ' -f1)\" = $want"
ok "p2: clean ext4 labelled nzroot" "sudo -n e2fsck -fn $P2 && test \"\$(sudo -n e2label $P2)\" = nzroot"
ok "p2: no SSH key in the public system" "! sudo -n debugfs -R 'stat /root/.ssh/authorized_keys' $P2 2>/dev/null | grep -q Type:"
ok "p2: console.conf points About at the boot partition's VERSION" "sudo -n debugfs -R 'cat /etc/nzeus/console.conf' $P2 2>/dev/null | grep -qx 'version_file = /mnt/stock/nzeus/VERSION'"
ok "p2: the data area is made new on first start (nzeus-datamount knows nzgrow)" "sudo -n debugfs -R 'cat /usr/local/sbin/nzeus-datamount' $P2 2>/dev/null | grep -q 'nzgrow'"
# p3 = small nzgrow; simulate the first start on a COPY of the partition (sparse)
SIZE=$(( ($(stat -c %s "$I") / 512 - 34 - 17833984 + 1) * 512 ))
T=$(mktemp -d /tmp/nc-p3.XXXXXX)
dd if="$I" of="$T/p3.img" bs=1M skip=$((17833984/2048)) count=16 status=none
truncate -s "$SIZE" "$T/p3.img"
P3=$(sudo -n losetup -f --show "$T/p3.img"); L="$L $P3"
ok "p3: a small ext4 labelled nzgrow" "test \"\$(sudo -n e2label $P3)\" = nzgrow"
printf 'NZ_DATA_DEV=%s\nNZ_DATA_LABEL=nzdata\nNZ_DATA_DIR=%s/mnt\n' "$P3" "$T" > "$T/conf"
printf '#!/bin/sh\necho "$*" > %s/mounted\n' "$T" > "$T/fake-mount"; chmod 755 "$T/fake-mount"
sudo -n env NZ_CONF="$T/conf" NZ_MOUNTS=/dev/null NZ_KMSG="$T/kmsg" NZ_MOUNT="$T/fake-mount" sh "$DM" > "$T/out" 2>&1
blocks=$(sudo -n dumpe2fs -h "$P3" 2>/dev/null | awk -F: '/^Block count/ { gsub(/ /, "", $2); print $2 }')
ok "first start: the data area fills the whole partition ($((SIZE / 1048576)) MiB)" "test '$blocks' = $((SIZE / 4096))"
ok "first start: now nzdata, clean, mounted at /data" "test \"\$(sudo -n e2label $P3)\" = nzdata && sudo -n e2fsck -fn $P3 && grep -q '$P3' '$T/mounted'"
sudo -n losetup -d "$P3"; L=${L/ $P3/}
# (the simulated start made /data/nzeus in it as root; only ever a mktemp folder in /tmp)
case "$T" in /tmp/nc-p3.?*) sudo -n rm -rf --one-file-system -- "$T" ;; esac
echo "newcard linux check: $pass passed, $fail failed"
test "$fail" = 0
