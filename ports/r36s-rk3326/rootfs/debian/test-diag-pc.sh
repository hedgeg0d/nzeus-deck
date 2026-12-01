#!/bin/bash
# test-diag-pc.sh [WORK_DIR] - PC test of nzeus-diag (the bring-up report):
#   1. syntax with dash and bash
#   2. a FAKE /sys + /proc (backlight, drm, fb0, udc, debugfs files): every
#      value shows up in the report, each line starts with "nzdiag| "
#   3. it only READS: nothing in the fake tree changes (checksums before/after)
#   4. missing files are reported as "(missing)", the script still ends with rc 0
#   5. the init script only starts it when /etc/nzeus/diag-at-boot exists
# Proves the PC side only, not the console's drivers.
#   bash ports/r36s-rk3326/rootfs/debian/test-diag-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
D=$HERE/overlay/usr/local/sbin/nzeus-diag
I=$HERE/overlay/etc/init.d/nzeus-diag
T=${1:-$(mktemp -d /tmp/nzeus-diag-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

ok "syntax: nzeus-diag with dash and bash" "dash -n '$D' && bash -n '$D'"
ok "syntax: init.d/nzeus-diag with dash" "dash -n '$I'"
ok "init.d: LSB header, Provides: nzeus-diag" "grep -q '^# Provides: *nzeus-diag\$' '$I'"
ok "init.d: needs the flag file" "grep -q 'FLAG=/etc/nzeus/diag-at-boot' '$I' && grep -q 'test -e \"\$FLAG\" || exit 0' '$I'"
ok "build-debian.sh enables nzeus-diag" "grep -qE '^for n in .* nzeus-diag( |;)' '$HERE/build-debian.sh'"
ok "the flag file is NOT in the overlay (release: off)" "! test -e '$HERE/overlay/etc/nzeus/diag-at-boot'"

# ---- fake console
F=$T/fake
rm -rf "$F"
mkdir -p "$F/sys/class/backlight/backlight" "$F/sys/class/drm/card0-DSI-1" "$F/sys/class/graphics/fb0" \
         "$F/sys/class/udc/ff300000.usb" "$F/sys/kernel/debug/dri/0" "$F/sys/kernel/debug/regulator" \
         "$F/sys/kernel/debug/usb/ff300000.usb" "$F/sys/kernel/debug/clk" "$F/proc"
B=$F/sys/class/backlight/backlight
echo raw > "$B/type"; echo 4095 > "$B/max_brightness"; echo 4095 > "$B/brightness"; echo 0 > "$B/actual_brightness"; echo 0 > "$B/bl_power"
echo "pwm-1 ((null)): requested enabled period: 25000 ns duty: 25000 ns" > "$F/sys/kernel/debug/pwm"
C=$F/sys/class/drm/card0-DSI-1
echo connected > "$C/status"; echo enabled > "$C/enabled"; echo On > "$C/dpms"; echo 640x480 > "$C/modes"
echo rockchipdrmfb > "$F/sys/class/graphics/fb0/name"; echo 0 > "$F/sys/class/graphics/fb0/blank"
printf 'plane[31]: Smart0-win0\n\tcrtc=video_port0\n' > "$F/sys/kernel/debug/dri/0/state"
echo " vcc18_lcd0_n   1  1  0 unknown 1800mV" > "$F/sys/kernel/debug/regulator/regulator_summary"
echo " gpio-13 (|vcc18_lcd0_n) out hi" > "$F/sys/kernel/debug/gpio"
echo "    dclk_vop   1 1 0 30000000" > "$F/sys/kernel/debug/clk/clk_summary"
U=$F/sys/class/udc/ff300000.usb
echo not-attached > "$U/state"; echo UNKNOWN > "$U/current_speed"
echo peripheral > "$F/sys/kernel/debug/usb/ff300000.usb/dr_mode"
echo "GOTGCTL = 0x000c0000" > "$F/sys/kernel/debug/usb/ff300000.usb/regdump"
echo " 66:  0  GICv2  98 Level  otg-bvalid" > "$F/proc/interrupts"
echo "123.45 0" > "$F/proc/uptime"; echo "root=/dev/mmcblk0p2 ro" > "$F/proc/cmdline"
printf '[1.0] dwc2 ff300000.usb: bound driver configfs-gadget\n[2.0] something else\n' > "$T/dmesg.txt"
sums() { (cd "$F" && find . -type f -exec sha256sum {} + | sort); }
before=$(sums)

run() { env NZ_SYS="$F/sys" NZ_PROC="$F/proc" NZ_OUT="$T/out.txt" NZ_SAVE="$T/save.txt" NZ_DMESG="cat $T/dmesg.txt" dash "$D" test; }
run; rc=$?
ok "rc 0" "test $rc = 0"
ok "every line starts with 'nzdiag| '" "test -s '$T/out.txt' && ! grep -qv '^nzdiag| ' '$T/out.txt'"
ok "saved copy = console copy" "cmp '$T/out.txt' '$T/save.txt'"
for want in "actual_brightness: 0" "max_brightness: 4095" "pwm-1 ((null)): requested enabled" "status: connected" "dpms: On" \
            "fb0/blank: 0" "Smart0-win0" "vcc18_lcd0_n" "gpio-13 (|vcc18_lcd0_n) out hi" "dclk_vop" \
            "state: not-attached" "dr_mode: peripheral" "regdump: GOTGCTL" "interrupts:" "otg-bvalid" \
            "bound driver configfs-gadget" "nzeus-modern pid:" "end of nzeus-diag test" "up 123.45 s"; do
    ok "report shows: $want" "grep -qF -- '$want' '$T/out.txt'"
done
ok "dmesg filter drops unrelated lines" "! grep -q 'something else' '$T/out.txt'"
ok "reads only: the fake /sys and /proc are unchanged" "test \"\$(sums)\" = \"\$before\""

rm -rf "$F/sys/class/backlight/backlight" "$F/sys/kernel/debug/pwm"
run; rc=$?
ok "no backlight device: says so, rc 0" "test $rc = 0 && grep -q 'no backlight device' '$T/out.txt' && grep -q 'debug/pwm: (missing)' '$T/out.txt'"

echo "== $pass passed, $fail failed"
test $fail = 0
