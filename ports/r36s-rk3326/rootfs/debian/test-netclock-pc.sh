#!/bin/sh
# test-netclock-pc.sh [WORK_DIR] - PC test of the clock-from-internet step:
# overlay/usr/local/sbin/nzeus-after-dhcp, and the DHCP script calling it
# (ports/r36s-hichip/usbhost/udhcpc.script). Stand-in programs only: nothing
# touches this PC's clock or network. Runs each case with dash.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../../.." && pwd)
HOOK=$HERE/overlay/usr/local/sbin/nzeus-after-dhcp
DHCP=$REPO/ports/r36s-hichip/usbhost/udhcpc.script
W=${1:-$(mktemp -d /tmp/nz-netclock.XXXXXX)}
mkdir -p "$W"
pass=0; fail=0
ok() { if sh -c "$2"; then pass=$((pass + 1)); echo "PASS  $1"; else fail=$((fail + 1)); echo "FAIL  $1"; fi; }

# a stand-in nzeus-fetch: logs its arguments; FAIL_SITES = sites that fail
cat > "$W/fake-fetch" << 'EOF'
#!/bin/sh
echo "$*" >> "$NZ_T/fetch.log"
for a; do last=$a; done
case " $FAIL_SITES " in *" $last "*) echo "nzeus-fetch: could not reach $last" >&2; exit 2 ;; esac
exit 0
EOF
cat > "$W/fake-clock" << 'EOF'
#!/bin/sh
echo "$*" >> "$NZ_T/clock.log"
EOF
chmod 755 "$W/fake-fetch" "$W/fake-clock"

run() {    # run CASE FAIL_SITES -> runs the hook in $W/CASE
    T=$W/$1; rm -rf "$T"; mkdir -p "$T/run"
    env NZ_T="$T" FAIL_SITES="$2" NZ_FETCH="$W/fake-fetch" NZ_CLOCK="$W/fake-clock" NZ_RUN="$T/run" \
        NZ_KMSG="$T/kmsg" NZ_WAIT=0 NZ_TRIES=2 NZ_SITES="https://a.test https://b.test" \
        dash "$HOOK" bound wlan0
    echo $? > "$T/exit"
}

run first ""
T=$W/first
ok "first site works: clock set once, saved, logged" \
   "test \$(cat $T/exit) = 0 && test \$(wc -l < $T/fetch.log) = 1 && grep -q -- '--set-clock-from-date' $T/fetch.log && grep -q 'https://a.test\$' $T/fetch.log && grep -qx save $T/clock.log && test -e $T/run/nzeus-netclock.done && grep -q 'set from https://a.test' $T/kmsg"
ok "the lock folder is removed at the end" "! test -e $T/run/nzeus-netclock.lock"

# done already: a renew later in the same start does nothing
env NZ_T="$T" FAIL_SITES="" NZ_FETCH="$W/fake-fetch" NZ_CLOCK="$W/fake-clock" NZ_RUN="$T/run" \
    NZ_KMSG="$T/kmsg" NZ_WAIT=0 dash "$HOOK" renew wlan0
ok "second call after success: no new request" "test \$(wc -l < $T/fetch.log) = 1"

run second "https://a.test"
T=$W/second
ok "first site fails: the second one sets it" \
   "test \$(cat $T/exit) = 0 && test \$(wc -l < $T/fetch.log) = 2 && grep -q 'set from https://b.test' $T/kmsg"

run none "https://a.test https://b.test"
T=$W/none
ok "every site fails: 2 rounds x 2 sites, exit 1, not saved, no done file, logged" \
   "test \$(cat $T/exit) = 1 && test \$(wc -l < $T/fetch.log) = 4 && ! test -e $T/clock.log && ! test -e $T/run/nzeus-netclock.done && grep -q 'not set from the internet (could not reach https://b.test)' $T/kmsg"

# another copy at work (lock folder there): this one does nothing
T=$W/locked; rm -rf "$T"; mkdir -p "$T/run/nzeus-netclock.lock"
env NZ_T="$T" FAIL_SITES="" NZ_FETCH="$W/fake-fetch" NZ_CLOCK="$W/fake-clock" NZ_RUN="$T/run" \
    NZ_KMSG="$T/kmsg" dash "$HOOK" bound wlan0
ok "another copy running: no request, its lock left alone" "! test -e $T/fetch.log && test -d $T/run/nzeus-netclock.lock"

# the DHCP script: calls the hook after "bound", with no hook file it is as before
T=$W/dhcp; rm -rf "$T"; mkdir -p "$T"
cat > "$T/fake-ip" << 'EOF'
#!/bin/sh
echo "ip $*" >> "$NZ_T/ip.log"
EOF
cat > "$T/hook" << 'EOF'
#!/bin/sh
echo "$*" > "$NZ_T/hook.args"
EOF
chmod 755 "$T/fake-ip" "$T/hook"
env NZ_T="$T" NZ_IP="$T/fake-ip" NZ_RESOLV="$T/resolv.conf" NZ_KMSG="$T/kmsg" NZ_DHCP_HOOK="$T/hook" \
    interface=wlan0 ip=192.168.1.50 mask=24 router=192.168.1.1 dns=1.1.1.1 dash "$DHCP" bound
i=0; while ! test -e "$T/hook.args" && test $i -lt 50; do sleep 0.1; i=$((i + 1)); done
ok "udhcpc.script bound: address set, then the hook runs with 'bound wlan0'" \
   "grep -q 'addr add 192.168.1.50/24 dev wlan0' $T/ip.log && grep -qx 'bound wlan0' $T/hook.args"
rm -f "$T/hook.args"
env NZ_T="$T" NZ_IP="$T/fake-ip" NZ_RESOLV="$T/resolv.conf" NZ_KMSG="$T/kmsg" NZ_DHCP_HOOK="$T/hook" \
    interface=wlan0 dash "$DHCP" leasefail
sleep 0.3
ok "udhcpc.script leasefail: no hook" "! test -e $T/hook.args"
env NZ_T="$T" NZ_IP="$T/fake-ip" NZ_RESOLV="$T/resolv.conf" NZ_KMSG="$T/kmsg" NZ_DHCP_HOOK="$T/no-such-hook" \
    interface=wlan0 ip=192.168.1.50 mask=24 dash "$DHCP" bound > "$T/nohook.out" 2>&1
e=$?
ok "udhcpc.script with no hook file (the HiChip): exit 0, no message" "test $e = 0 && ! test -s $T/nohook.out"

echo "netclock: $pass passed, $fail failed"
test "$fail" = 0
