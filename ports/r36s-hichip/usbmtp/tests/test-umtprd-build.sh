#!/bin/bash
# test-umtprd-build.sh BUILD_DIR UMTPRD_MIPSEL - run by build-umtprd.sh after the
# build (PC only, no USB, nothing touches a device):
#   1. the console program starts under qemu-mipsel, reads the NZEUS config
#      (usb-mtp.sh config) and stops cleanly because there is no USB here
#   2. a PC build that is told "no POSIX message queues" (as on the console's
#      kernel) keeps going with its lock file instead of stopping at once
#   3. the name rule: a name from the PC never reaches another folder
set -u
B=$1
PROG=$2
HERE=$(cd "$(dirname "$0")" && pwd)
MTP=$HERE/../usb-mtp.sh
T=$B/tests
rm -rf "$B/tests" && mkdir -p "$T/sd" "$T/state"
pass=0
fail=0
ok() {   # ok NAME COMMAND...
    if eval "$2" > /dev/null 2>&1; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi
}

# the config usb-mtp.sh writes, pointed at folders of this test (no FunctionFS here)
NZ_SDCARD=$T/sd NZ_FFS_DIR=$T/no-ffs NZ_USBMTP_STATE=$T/state sh "$MTP" config > "$T/umtprd.conf"

echo "== 1. console program under qemu-mipsel"
QEMU=$(command -v qemu-mipsel-static || command -v qemu-mipsel)
# qemu's mq_open answers "Invalid argument" here, so the program uses its lock
# file /run/umtprd.lock (as on the console): -L gives it a writable one
mkdir -p "$T/root/run" && : > "$T/root/run/umtprd.lock"
timeout 30 "$QEMU" -L "$T/root" "$PROG" -conf "$T/umtprd.conf" > "$T/qemu.log" 2>&1
echo "   exit code $? (no USB here: a stop is expected)"
ok "qemu: reads the NZEUS config" "grep -q 'Product string : NZEUS Deck' '$T/qemu.log'"
ok "qemu: two storages, Games read-write (flags 0), SD card read-only (flags 1)" \
   "test \$(grep -c 'Add storage' '$T/qemu.log') = 2 && grep -q 'Add storage Games - Root Path: $T/sd/nzeus/games - .*Flags: 0x00000000' '$T/qemu.log' && grep -q 'Add storage SD card - Root Path: $T/sd - .*Flags: 0x00000001' '$T/qemu.log'"
ok "qemu: FunctionFS mode, paths from the config" "grep -q 'USB FunctionFS Mode' '$T/qemu.log' && grep -q 'USB Device path : $T/no-ffs/ep0' '$T/qemu.log'"
ok "qemu: stops cleanly without USB" "grep -q 'USB Init failed' '$T/qemu.log'"

echo "== 2. no POSIX message queues (as on the console)"
cat > "$T/nomq.c" <<'EOF'
/* stands in for mq_open on a kernel without CONFIG_POSIX_MQUEUE */
#include <errno.h>
#include <mqueue.h>
mqd_t __wrap_mq_open(const char *name, int flags, ...) { (void)name; (void)flags; errno = ENOSYS; return (mqd_t)-1; }
EOF
cp -a "$B/src" "$T/x86"
(cd "$T/x86" && CFLAGS="-DUMTPRD_LOCK_FILE=\\\"$T/umtprd.lock\\\" -Wno-unused-result" \
    LDFLAGS="$T/nomq.c -Wl,--wrap=mq_open" make CC=gcc -j"$(nproc)" > "$T/x86-make.log" 2>&1)
ok "pc build with 'no message queues'" "test -x '$T/x86/umtprd'"
timeout 30 "$T/x86/umtprd" -conf "$T/umtprd.conf" > "$T/nomq.log" 2>&1
ok "no message queue: keeps going with the lock file" "grep -q 'No message queue: running without -cmd:' '$T/nomq.log' && test -f '$T/umtprd.lock'"
ok "no message queue: reaches the USB step (it did not stop at once)" "grep -q 'USB Init failed' '$T/nomq.log'"
# a second copy while the lock is held is refused
( flock -x 9; timeout 30 "$T/x86/umtprd" -conf "$T/umtprd.conf" > "$T/nomq2.log" 2>&1 ) 9> "$T/umtprd.lock"
ok "no message queue: one copy only (lock held -> refused)" "grep -q 'already running' '$T/nomq2.log'"

echo "== 3. names from the PC"
gcc -Wall -Werror -I"$B/src/inc" -o "$T/name_test" "$HERE/name_test.c" "$B/src/src/usbstring.c" > "$T/name-build.log" 2>&1
"$T/name_test" | sed 's/^/   /'
ok "name rule (no '/', never '.' or '..')" "'$T/name_test'"

echo "umtprd build tests: $pass passed, $fail failed"
test "$fail" = 0
