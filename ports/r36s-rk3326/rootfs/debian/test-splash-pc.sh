#!/bin/bash
# test-splash-pc.sh [WORK_DIR] - PC test of nzeus-splash (start-up picture) and
# the boot settings that keep kernel text off the screen:
#   1. syntax (dash, bash), init.d header runs after kmod in runlevel S
#   2. a FAKE screen (a file) gets exactly the picture's pixels (BMP minus its
#      54-byte header); the frame buffer text console is unbound, others not
#   3. no screen / a wrong picture: nothing written, rc 0, quick
#   4. apply-overlay installs the picture; build-debian enables nzeus-splash and
#      the boot line has no console=tty0
# Proves the PC side only, not the console's screen.
#   bash ports/r36s-rk3326/rootfs/debian/test-splash-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../../.." && pwd)
S=$HERE/overlay/usr/local/sbin/nzeus-splash
I=$HERE/overlay/etc/init.d/nzeus-splash
LOGO=$REPO/apps/bootlogo/xgame-logo.bmp
T=${1:-$(mktemp -d /tmp/nzeus-splash-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

ok "syntax: nzeus-splash with dash and bash" "dash -n '$S' && bash -n '$S'"
ok "syntax: init.d/nzeus-splash with dash" "dash -n '$I'"
ok "init.d: runs in runlevel S after kmod (the screen driver is a module)" \
   "grep -q '^# Required-Start: *kmod\$' '$I' && grep -q '^# Default-Start: *S\$' '$I'"
ok "the picture is the 640x480 32-bit top-down BMP (1228854 bytes, pixels at 54)" \
   "test \$(wc -c < '$LOGO') = 1228854 && test \"\$(head -c 2 '$LOGO')\" = BM"

fresh() {
    rm -rf "$T/f"; mkdir -p "$T/f/sys/class/vtconsole/vtcon0" "$T/f/sys/class/vtconsole/vtcon1"
    echo "(S) dummy device" > "$T/f/sys/class/vtconsole/vtcon0/name"; echo 1 > "$T/f/sys/class/vtconsole/vtcon0/bind"
    echo "(M) frame buffer device" > "$T/f/sys/class/vtconsole/vtcon1/name"; echo 1 > "$T/f/sys/class/vtconsole/vtcon1/bind"
    : > "$T/f/fb0"
}
run() { env NZ_SPLASH="${PIC:-$LOGO}" NZ_FB="$T/f/fb0" NZ_SYS="$T/f/sys" NZ_SPLASH_WAIT=3 dash "$S"; }

fresh; out=$(run); rc=$?
tail -c 1228800 "$LOGO" > "$T/pixels"
ok "rc 0" "test $rc = 0"
ok "screen gets exactly the picture's pixels" "cmp '$T/f/fb0' '$T/pixels'"
ok "frame buffer text console unbound" "test \"\$(cat '$T/f/sys/class/vtconsole/vtcon1/bind')\" = 0"
ok "the dummy console is left alone" "test \"\$(cat '$T/f/sys/class/vtconsole/vtcon0/bind')\" = 1"
ok "says so in plain words" "echo \"\$out\" | grep -q 'picture shown' && echo \"\$out\" | grep -q 'text console off'"

fresh; rm "$T/f/fb0"; start=$(date +%s); out=$(run); rc=$?; took=$(( $(date +%s) - start ))
ok "no screen: rc 0, no picture, gives up quickly" "test $rc = 0 && echo \"\$out\" | grep -q 'no picture' && test $took -le 2 && ! test -e '$T/f/fb0'"

fresh; head -c 1000 "$LOGO" > "$T/bad.bmp"; out=$(PIC="$T/bad.bmp" run); rc=$?
ok "wrong picture: rc 0, screen untouched" "test $rc = 0 && ! test -s '$T/f/fb0'"

# the build pieces
ok "apply-overlay installs the picture as splash.bmp" "grep -q 'usr/local/share/nzeus/splash.bmp' '$HERE/apply-overlay.sh'"
ok "build-debian enables nzeus-splash" "grep -q 'nzeus-usb nzeus-splash nzeus-rootfs' '$HERE/build-debian.sh'"
ok "boot line: kernel text to serial only (no console=tty0), cursor off" \
   "grep -E '^  APPEND ' '$HERE/build-debian.sh' | grep -v -q 'console=tty0' && grep -E '^  APPEND ' '$HERE/build-debian.sh' | grep -q 'console=ttyS5,1500000n8' && grep -E '^  APPEND ' '$HERE/build-debian.sh' | grep -q 'vt.global_cursor_default=0'"

echo "== $pass passed, $fail failed"
test $fail = 0
