#!/bin/sh
# test-datagrow-pc.sh - PC test of overlay/usr/local/sbin/nzeus-datamount making a
# new card's data area (label nzgrow) new over its whole partition, and leaving
# every other one alone.
# Real e2fsprogs on loop devices made from (sparse) files in /tmp: run it with
# sudo (losetup). Nothing but those files is touched; mount is a stand-in.
# Card sizes: 256 MiB, and real ones (a 32 GB card and the XRE3326W's 94 GB card,
# where growing with resize2fs failed half way on 2026-12-01).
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

# part NAME LABEL [SIZE]: a "partition" (sparse file, 256M unless SIZE is given)
# with a 16 MiB ext4 at its start, made like the release's data.img
part() {
    truncate -s "${3:-256M}" "$W/$1.img"
    mke2fs -q -t ext4 -b 4096 -L "$2" "$W/$1.img" 16M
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
bytes() { blockdev --getsize64 "$1"; }
mkdir -p "$W/new" "$W/old" "$W/other" "$W/card32" "$W/card94" "$W/broken"

# 1) a new card: nzgrow is made new over the whole partition, becomes nzdata, is mounted
L=$(part new nzgrow)
run "$L" new
B=$(blocks "$L"); ok "nzgrow: fills the whole 256 MiB partition (65536 blocks)" "test '$B' = 65536"
ok "nzgrow: labelled nzdata afterwards" "test \"\$(e2label $L)\" = nzdata"
ok "nzgrow: mounted at /data" "grep -q '$L $W/new-mnt' '$W/new/mount.log'"
ok "nzgrow: clean (e2fsck -fn)" "e2fsck -fn $L > /dev/null 2>&1"
ok "nzgrow: says so" "grep -q 'made, now nzdata' '$W/new.out'"

# 2) the next start: nzdata now, nothing is made again
rm -f "$W/new/mount.log"; run "$L" new
ok "second start: mounted, not made new again" "grep -q '$L' '$W/new/mount.log' && ! grep -q 'making' '$W/new.out'"

# 3) real card sizes: a 32 GB card and the XRE3326W's 94 GB card (its p3 =
#    94371840000/512 - 34 - 17833984 sectors). resize2fs broke these.
L32=$(part card32 nzgrow $(( (31914983424 / 512 - 34 - 17833984) * 512 )))
run "$L32" card32
ok "32 GB card: fills the whole partition" "test '$(blocks "$L32")' = $(( $(bytes "$L32") / 4096 ))"
ok "32 GB card: nzdata, clean, mounted" "test \"\$(e2label $L32)\" = nzdata && e2fsck -fn $L32 > /dev/null 2>&1 && grep -q '$L32' '$W/card32/mount.log'"
L94=$(part card94 nzgrow $(( (94371840000 / 512 - 34 - 17833984) * 512 )))
run "$L94" card94
ok "94 GB card (XRE3326W): fills the whole partition" "test '$(blocks "$L94")' = $(( $(bytes "$L94") / 4096 ))"
ok "94 GB card (XRE3326W): nzdata, clean, mounted" "test \"\$(e2label $L94)\" = nzdata && e2fsck -fn $L94 > /dev/null 2>&1 && grep -q '$L94' '$W/card94/mount.log'"

# 4) a broken nzgrow (what the old resize2fs left behind on 2026-12-01): still made new
L5=$(part broken nzgrow $(( (94371840000 / 512 - 34 - 17833984) * 512 )))
resize2fs "$L5" > /dev/null 2>&1   # fails half way, like on the console
ok "broken nzgrow: really broken before the start (e2fsck -fn fails)" "! e2fsck -fn $L5 > /dev/null 2>&1"
run "$L5" broken
ok "broken nzgrow: made new, nzdata, clean, mounted" "test \"\$(e2label $L5)\" = nzdata && e2fsck -fn $L5 > /dev/null 2>&1 && grep -q '$L5' '$W/broken/mount.log'"

# 5) a test card's nzdata (small, in a bigger partition): NEVER made new
L2=$(part old nzdata)
echo keep > "$W/keep.txt"; debugfs -w -R "write $W/keep.txt keep.txt" "$L2" > /dev/null 2>&1
run "$L2" old
B=$(blocks "$L2"); ok "nzdata in a bigger partition: left alone (still 4096 blocks)" "test '$B' = 4096"
ok "nzdata: its files are still there" "debugfs -R 'cat keep.txt' $L2 2>/dev/null | grep -qx keep"
ok "nzdata: mounted as before" "grep -q '$L2 $W/old-mnt' '$W/old/mount.log'"

# 6) another label: left alone, not mounted
L3=$(part other games)
run "$L3" other
B=$(blocks "$L3"); ok "label 'games': left alone, not mounted" "test '$B' = 4096 && ! test -e '$W/other/mount.log' && grep -q \"label is 'games'\" '$W/other.out'"

echo "datagrow: $pass passed, $fail failed"
test "$fail" = 0
