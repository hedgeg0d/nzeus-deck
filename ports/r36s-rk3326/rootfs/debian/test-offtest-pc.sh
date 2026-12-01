#!/bin/bash
# test-offtest-pc.sh [WORK_DIR] - PC test of nzeus-offtest (the console switches
# itself off once, for the serial power-off test), with a FAKE poweroff:
#   - no flag: does nothing
#   - flag: saves the PMIC registers, marks "done", then calls poweroff
#   - second start: "already done", no poweroff
#   - the kernel-log line is written
#   - init.d + build-debian enable it
# Proves the PC side only, not that the console really switches off.
#   bash ports/r36s-rk3326/rootfs/debian/test-offtest-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S=$HERE/overlay/usr/local/sbin/nzeus-offtest
I=$HERE/overlay/etc/init.d/nzeus-offtest
T=${1:-$(mktemp -d /tmp/nzeus-offtest-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

ok "nzeus-offtest: dash syntax" "dash -n '$S'"
ok "init.d: dash syntax, Provides nzeus-offtest, runlevels 2-5" "dash -n '$I' && grep -q '^# Provides: *nzeus-offtest\$' '$I' && grep -q '^# Default-Start: *2 3 4 5\$' '$I'"
ok "init.d: needs the flag and /data" "grep -q 'offtest-at-boot' '$I' && grep -q 'mountpoint -q /data' '$I'"
ok "build-debian enables nzeus-offtest" "grep -q 'nzeus-testlog nzeus-offtest; do' '$HERE/build-debian.sh'"
ok "flag file is NOT in the overlay (release: off)" "! test -e '$HERE/overlay/etc/nzeus/offtest-at-boot'"

# a fake console: data area, kernel log file, fake debugfs with an RK817 regmap, fake poweroff
F=$T/f
fake() {
    rm -rf "$F"; mkdir -p "$F/data" "$F/debug/regmap/0-0020"
    printf '00: 12\nf4: 41\n' > "$F/debug/regmap/0-0020/registers"
    : > "$F/kmsg"
    printf '#!/bin/sh\necho called >> "%s/poweroff.calls"\n' "$F" > "$F/poweroff"; chmod +x "$F/poweroff"
}
run() {   # run [flag]: start nzeus-offtest on the fake console (delay 0)
    NZ_OFFTEST_FLAG=$F/${1:-noflag} NZ_DATA=$F/data NZ_OFFTEST_DELAY=0 NZ_KMSG=$F/kmsg \
        NZ_POWEROFF=$F/poweroff NZ_DEBUGFS=$F/debug dash "$S" > "$F/out" 2>&1
}

fake; run
ok "no flag: no poweroff, nothing written" "! test -e '$F/poweroff.calls' && ! test -e '$F/data/nzeus/testlog/offtest-done'"

fake; : > "$F/flag"; run flag
ok "flag: poweroff called once" "test \"\$(cat '$F/poweroff.calls' 2>/dev/null)\" = called"
ok "flag: offtest-done written" "test -s '$F/data/nzeus/testlog/offtest-done'"
ok "flag: PMIC registers saved" "grep -q 'f4: 41' '$F/data/nzeus/testlog/offtest-pmic.txt'"
ok "flag: kernel-log lines written" "grep -q 'NZEUS OFFTEST: calling' '$F/kmsg' && grep -q 'NZEUS OFFTEST: switching off by itself' '$F/kmsg'"

run flag
ok "second start: no second poweroff" "test \"\$(wc -l < '$F/poweroff.calls')\" = 1"
ok "second start: says already done" "grep -q 'already done' '$F/out'"

fake; : > "$F/flag"; rm -rf "$F/debug/regmap"; run flag
ok "no regmap in debugfs: still switches off" "test -e '$F/poweroff.calls' && test -e '$F/data/nzeus/testlog/offtest-pmic.txt'"

echo "offtest PC test: $pass passed, $fail failed"
test "$fail" = 0
