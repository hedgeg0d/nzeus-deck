#!/bin/bash
# test-rootcheck-pc.sh [WORK_DIR] - PC test of nzeus-rootcheck the way the RK3326
# console starts: no RAM system, so the kernel mounts the root itself and
# /proc/mounts calls it "/dev/root" (seen on the first real boot, 2026-11-29).
# Runs the script with dash on FAKE folders (mounts, mountinfo, /sys/class/block)
# and stand-ins for blockdev/e2label/e2fsck/mount. Proves the PC side only.
#   sudo bash ports/r36s-rk3326/rootfs/debian/test-rootcheck-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S=$HERE/overlay/usr/local/sbin/nzeus-rootcheck
T=${1:-$(mktemp -d /tmp/nzeus-rootcheck-test.XXXXXX)}
mkdir -p "$T"
test "$(id -u)" = 0 || { echo "run as root (sudo): mknod needs it"; exit 2; }
command -v dash > /dev/null || { echo "missing dash"; exit 2; }
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

F=$T/fake
SH=$T/shims
mkdir -p "$SH"
mkshim() { printf '#!/bin/sh\n%s\n' "$2" > "$SH/$1"; chmod 755 "$SH/$1"; }
# blockdev: --getro reads, --setro writes the fake read-only flag
mkshim blockdev "case \"\$1\" in --getro) cat $F/ro_\${2##*/} 2>/dev/null || echo 0 ;; --setro) echo 1 > $F/ro_\${2##*/} ;; *) exit 1 ;; esac"
mkshim e2label "cat $F/label_\${1##*/} 2>/dev/null"
mkshim e2fsck "echo \"\$*\" >> $F/e2fsck.log; for a; do last=\$a; done; exit \$(cat $F/fsck_rc 2>/dev/null || echo 0)"
mkshim mount "echo \"\$*\" >> $F/mount.log; exit 0"

# fresh [ROOT_BY_NUMBER]: an RK3326-like console, root mounted by the kernel as /dev/root
fresh() {
    rm -rf "$F"; mkdir -p "$F/run" "$F/dev" "$F/sys/mmcblk0p2"
    mknod "$F/dev/mmcblk0p2" b 7 250                 # loop250: never a real disk
    echo 0 > "$F/ro_mmcblk0p1"                       # the kernel does NOT mark p1 by itself
    echo nzroot > "$F/label_mmcblk0p2"
    echo 179:2 > "$F/sys/mmcblk0p2/dev"
    cat > "$F/sdroot.conf" <<EOF
NZ_ROOT_DEV=$F/dev/mmcblk0p2
NZ_ROOT_LABEL=nzroot
NZ_MAKE_READONLY="$F/dev/mmcblk0p1"
NZ_NEVER_WRITE="$F/dev/mmcblk0p1"
EOF
    test "${1:-1}" = 1 && echo NZ_ROOT_BY_NUMBER=1 >> "$F/sdroot.conf"
    echo "/dev/root / ext4 ro,relatime 0 0" > "$F/mounts"
    echo "18 1 179:2 / / ro,relatime shared:1 - ext4 /dev/root ro" > "$F/mountinfo"
    : > "$F/e2fsck.log"; : > "$F/mount.log"
}
run() {
    env -i PATH="$SH:/usr/sbin:/usr/bin:/sbin:/bin" NZ_CONF="$F/sdroot.conf" NZ_MOUNTS="$F/mounts" \
        NZ_MOUNTINFO="$F/mountinfo" NZ_SYSBLOCK="$F/sys" NZ_RUN="$F/run" NZ_KMSG="$F/kmsg" \
        NZ_MOUNT="$SH/mount" dash "$S" 2>&1
}
no_change() { ! test -s "$F/e2fsck.log" && ! test -s "$F/mount.log" && grep -q '^ro ' "$F/run/nzroot-state"; }

dash -n "$S" && bash -n "$S"; ok "syntax: dash and bash" "test $? = 0"

fresh; out=$(run)
ok "/dev/root with the right number 179:2 -> e2fsck -p on p2, then read-write" \
   "test \"\$(cat '$F/e2fsck.log')\" = '-p $F/dev/mmcblk0p2' && grep -qx -- '-o remount,rw,noatime,errors=remount-ro /' '$F/mount.log' && grep -q '^rw e2fsck=0' '$F/run/nzroot-state'"
ok "p1 (stock boot files) made read-only first" "test \"\$(cat '$F/ro_mmcblk0p1')\" = 1"

fresh; echo "18 1 179:3 / / ro,relatime shared:1 - ext4 /dev/root ro" > "$F/mountinfo"; out=$(run)
ok "/dev/root with another number (179:3) -> stays read-only, no e2fsck" "no_change"

fresh; rm -rf "$F/sys/mmcblk0p2"; out=$(run)
ok "/dev/root but p2 missing in /sys -> stays read-only" "no_change"

fresh; : > "$F/mountinfo"; out=$(run)
ok "/dev/root but no '/' in mountinfo -> stays read-only" "no_change"

fresh 0; out=$(run)
ok "/dev/root WITHOUT NZ_ROOT_BY_NUMBER (HiChip rule) -> stays read-only" "no_change && grep -q \"root is '/dev/root'\" '$F/run/nzroot-state'"

fresh; echo other > "$F/label_mmcblk0p2"; out=$(run)
ok "right number but wrong label -> stays read-only" "no_change"

fresh; echo 4 > "$F/fsck_rc"; out=$(run)
ok "right number, e2fsck rc 4 -> stays read-only, no remount" "! test -s '$F/mount.log' && grep -q '^ro ' '$F/run/nzroot-state'"

fresh; echo "$F/dev/mmcblk0p2 / ext4 ro 0 0" > "$F/mounts"; out=$(run)
ok "root shown by its real name (as with a RAM system) -> still works" "grep -q '^rw e2fsck=0' '$F/run/nzroot-state'"

# the real settings file of this port must turn the rule on
ok "sdroot.conf of this port: NZ_ROOT_BY_NUMBER=1" "grep -qx 'NZ_ROOT_BY_NUMBER=1' '$HERE/overlay/etc/nzeus/sdroot.conf'"

echo "== $pass passed, $fail failed"
test $fail = 0
