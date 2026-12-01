#!/bin/bash
# test-testlog-pc.sh [WORK_DIR] - PC test of nzeus-testlog (the no-wires test log):
#   1. Python syntax, init.d header, flag file, enabled in build-debian.sh
#   2. a FAKE console (input event files, power_supply, udc, usb_role, a diag
#      report): the log gets every button, the stick range, the headphone
#      switch, battery lines, USB state, the diag copy and a summary
#   3. it only READS the fake console (checksums before/after) and numbers
#      its files boot-1.txt, boot-2.txt...
# Proves the PC side only, not the console's drivers.
#   bash ports/r36s-rk3326/rootfs/debian/test-testlog-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
L=$HERE/overlay/usr/local/sbin/nzeus-testlog
I=$HERE/overlay/etc/init.d/nzeus-testlog
T=${1:-$(mktemp -d /tmp/nzeus-testlog-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

ok "python3 compiles nzeus-testlog" "python3 -m py_compile '$L' && rm -rf '$(dirname "$L")/__pycache__'"
ok "init.d: dash syntax, after nzeus-data, needs the flag and /data" \
   "dash -n '$I' && grep -q '^# Required-Start: *\$local_fs nzeus-data\$' '$I' && grep -q 'FLAG=/etc/nzeus/testlog-at-boot' '$I' && grep -q 'mountpoint -q /data' '$I'"
ok "flag file NOT in the overlay (release: off)" "! test -e '$HERE/overlay/etc/nzeus/testlog-at-boot'"
ok "build-debian enables nzeus-testlog" "grep -qE '^for n in .* nzeus-testlog( |;)' '$HERE/build-debian.sh'"

F=$T/fake
rm -rf "$F"; mkdir -p "$F/dev/input" "$F/sys/class/input/event0/device" "$F/sys/class/input/event1/device" \
    "$F/sys/class/input/event2/device" "$F/sys/class/power_supply/rk817-battery" "$F/sys/class/power_supply/rk817-charger" \
    "$F/sys/class/udc/ff300000.usb" "$F/sys/class/usb_role/ff300000.usb-role-switch" "$F/run" "$F/data"
echo gpio-keys > "$F/sys/class/input/event0/device/name"
echo adc-joystick > "$F/sys/class/input/event1/device/name"
echo "rk817_ext Headphones" > "$F/sys/class/input/event2/device/name"
# events: A press/release, START press, DPAD-UP press | stick X -1800..1700 | headphones in
python3 - "$F/dev/input" <<'EOF'
import struct, sys
E = struct.Struct("qqHHi"); d = sys.argv[1]
def w(name, evs):
    with open(f"{d}/{name}", "wb") as f:
        for t, c, v in evs: f.write(E.pack(0, 0, t, c, v))
w("event0", [(1, 304, 1), (1, 304, 0), (1, 315, 1), (1, 544, 1)])
w("event1", [(3, 0, 10), (3, 0, -1800), (3, 0, 1700), (3, 0, 5)])
w("event2", [(5, 2, 1)])
EOF
B=$F/sys/class/power_supply/rk817-battery
echo Discharging > "$B/status"; echo 92 > "$B/capacity"; echo 4040000 > "$B/voltage_now"
echo 1 > "$F/sys/class/power_supply/rk817-charger/online"
echo "not attached" > "$F/sys/class/udc/ff300000.usb/state"
echo device > "$F/sys/class/usb_role/ff300000.usb-role-switch/role"
# a USB stick plugged into the console (host mode) + an interface entry that must be skipped
mkdir -p "$F/sys/bus/usb/devices/1-1" "$F/sys/bus/usb/devices/1-1:1.0" "$F/sys/bus/usb/devices/usb1"
echo 0781 > "$F/sys/bus/usb/devices/1-1/idVendor"; echo 5567 > "$F/sys/bus/usb/devices/1-1/idProduct"
echo SanDisk > "$F/sys/bus/usb/devices/1-1/manufacturer"; echo "Cruzer Blade" > "$F/sys/bus/usb/devices/1-1/product"
echo 1d6b > "$F/sys/bus/usb/devices/usb1/idVendor"
printf 'nzdiag| ===== nzeus-diag first\nnzdiag| ===== end of nzeus-diag first\n' > "$F/run/nzeus-diag-first.txt"
: > "$F/kmsg"; echo "42.50 0" > "$F/uptime"
sums() { (cd "$F" && find . -path ./data -prune -o -type f -print0 | sort -z | xargs -0 sha256sum); }
before=$(sums)

run() { env NZ_TESTLOG_DIR="$F/data/nzeus/testlog" NZ_SYS="$F/sys" NZ_DEV="$F/dev" NZ_KMSG="$F/kmsg" \
        NZ_RUN="$F/run" NZ_UPTIME="$F/uptime" NZ_TESTLOG_SECONDS=3 NZ_TONE_FIRST=0.5 \
        NZ_TONE_CMD="echo tone >> $T/tones.txt; echo 'Playback device is plughw:0,0'; exit 124" \
        NZ_AMIXER_CMD="echo \"numid=1,iface=MIXER,name='Playback Mux'\"; echo '  : values=0'" python3 "$L"; }
rm -f "$T/tones.txt"
run; rc=$?
LOG=$F/data/nzeus/testlog/boot-1.txt
ok "rc 0, boot-1.txt written" "test $rc = 0 && test -s '$LOG'"
for want in "INPUT event0 = gpio-keys" "BUTTON A(south) pressed (gpio-keys)" "BUTTON A(south) released" \
            "BUTTON START pressed" "BUTTON DPAD-UP pressed" "STICK adc-joystick:left-X = -1800" \
            "range so far -1800..1700" "SWITCH headphones IN" "POWER rk817-battery: status=Discharging capacity=92 voltage_now=4040000" \
            "POWER rk817-charger: online=1" "USB udc: ff300000.usb=not attached | role switch: ff300000.usb-role-switch=device" \
            "devices plugged in: 1-1=0781:5567 'SanDisk Cruzer Blade'" \
            "SOUND| numid=1,iface=MIXER,name='Playback Mux'" "TONE playing 3 s at 440 Hz (0 s after start)" \
            "TONE playing 3 s at 440 Hz (headphones IN)" "TONE rc=124" "TONE| Playback device is plughw:0,0" \
            "DIAG report nzeus-diag-first.txt follows" "nzdiag| ===== end of nzeus-diag first" \
            "SUMMARY buttons seen: A(south) x1, DPAD-UP x1, START x1" "SUMMARY stick adc-joystick:left-X: -1800..1700" \
            "[    42.50]" "nzeus-testlog stop (time limit)"; do
    ok "log shows: $want" 'grep -qF -- "$want" "$LOG"'
done
ok "small stick moves inside the range are not logged" "! grep -q 'left-X = 5 ' '$LOG'"
ok "exactly two tones: the timed one + one after the headphone change" "test \$(wc -l < '$T/tones.txt') = 2"
ok "the sound controls are logged at start and after the headphone change" "test \$(grep -c 'SOUND rc=' '$LOG') = 2"
ok "USB interface entries and root hubs are not counted as devices" "! grep -q '1-1:1.0=\\|usb1=' '$LOG'"
ok "only reads the fake console (no setting changed)" "test \"\$(sums)\" = \"\$before\""
run
ok "second start writes boot-2.txt (boot-1 kept)" "test -s '$F/data/nzeus/testlog/boot-2.txt' && test -s '$LOG'"

echo "== $pass passed, $fail failed"
test $fail = 0
