#!/bin/sh
# test-datagrow-pc.sh - PC test of overlay/usr/local/sbin/nzeus-datamount growing
# a new card's data area (label nzgrow) and leaving every other one alone.
# Real e2fsprogs on loop devices made from files in /tmp: run it with sudo
# (losetup). Nothing but those files is touched; mount is a stand-in.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
DM=$HERE/overlay/usr/local/sbin/nzeus-datamount
test "$(id -u)" = 0 || { echo "run me with sudo (loop devices)"; exit 2; }
W=$(mktemp -d /tmp/nz-datagrow.XXXXXX)
pass=0; fail=0
ok() { if sh -c "$2"; then pass=$((pass + 1)); echo "PASS  $1"; else fail=$((fail + 1)); echo "FAIL  $1"; fi; }
LOOPS=""
cleanup() { for l in $LOOPS; do losetup -d "$l" 2>/dev/null; done; rm -rf "$W"; }
trap cleanup EXIT

# part NAME LABEL: a 256 MiB "partition" with a 16 MiB ext4 at its start
part() {
    truncate -s 256M "$W/$1.img"
    mke2fs -q -t ext4 -b 4096 -L "$2" -E offset=0 "$W/$1.img" 16M
    l=$(losetup -f --show "$W/$1.img"); LOOPS="$LOOPS $l"; echo "$l"
}
run() {   # run DEV CASE
    printf 'NZ_DATA_DEV=%s\nNZ_DATA_LABEL=nzdata\nNZ_DATA_DIR=%s/%s-mnt\n' "$1" "$W" "$2" > "$W/$2.conf"
    : > "$W/$2.mounts"
    cat > "$W/fake-mount" << 'EOF'
#!/bin/sh
echo "$*" >> "$NZ_T/mount.log"
EOF
    chmod 755 "$W/fake-mount"
    NZ_T="$W/$2" NZ_CONF="$W/$2.conf" NZ_MOUNTS="$W/$2.mounts" NZ_KMSG="$W/$2.kmsg" NZ_MOUNT="$W/fake-mount" \
        sh "$DM" > "$W/$2.out" 2>&1
}
blocks() { dumpe2fs -h "$1" 2>/dev/null | awk -F: '/^Block count/ { gsub(/ /, "", $2); print $2 }'; }
mkdir -p "$W/new" "$W/old" "$W/other"

# 1) a new card: nzgrow grows to the whole partition, becomes nzdata, is mounted
L=$(part new nzgrow)
run "$L" new
B=$(blocks "$L"); ok "nzgrow: grown to the whole 256 MiB partition (65536 blocks)" "test '$B' = 65536"
ok "nzgrow: labelled nzdata afterwards" "test \"\$(e2label $L)\" = nzdata"
ok "nzgrow: mounted at /data (after growing)" "grep -q '$L $W/new-mnt' '$W/new/mount.log'"
ok "nzgrow: clean after growing (e2fsck -fn)" "e2fsck -fn $L > /dev/null 2>&1"
ok "nzgrow: says so" "grep -q 'grown, now nzdata' '$W/new.out'"

# 2) the next start: nzdata now, nothing grows again (already full size)
rm -f "$W/new/mount.log"; run "$L" new
ok "second start: mounted, not grown again" "grep -q '$L' '$W/new/mount.log' && ! grep -q 'growing' '$W/new.out'"

# 3) a test card's nzdata (small, in a bigger partition): NEVER grown
L2=$(part old nzdata)
run "$L2" old
B=$(blocks "$L2"); ok "nzdata in a bigger partition: NOT grown (still 4096 blocks)" "test '$B' = 4096"
ok "nzdata: mounted as before" "grep -q '$L2 $W/old-mnt' '$W/old/mount.log'"

# 4) another label: not grown, not mounted
L3=$(part other games)
run "$L3" other
B=$(blocks "$L3"); ok "label 'games': not grown, not mounted" "test '$B' = 4096 &&! test -e '$W/other/mount.log' && grep -q \"label is 'games'\" '$W/other.out'"

echo "datagrow: $pass passed, $fail failed"
test "$fail" = 0
