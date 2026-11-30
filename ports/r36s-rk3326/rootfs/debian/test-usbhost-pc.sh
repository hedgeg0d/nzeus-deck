#!/bin/bash
# test-usbhost-pc.sh [WORK_DIR] - PC test of the RK3326 USB "Devices" mode helpers
# (overlay/usr/local/lib/nzeus/usbhost: usb-host-trial.sh, -confirm.sh, -off.sh)
# on a FAKE role switch (a folder with a "role" file):
#   - the answers core/deck-modern/nzeus-usbmode.sh waits for: USBHOST_TRIAL_STARTED,
#     state host-N, USBHOST_CONFIRMED, USBHOST_OFF
#   - the safety net: an unconfirmed trial goes back to device mode by itself
#   - no role switch / a switch that refuses: a clear error, never "started"
#   - the switch name comes from console.conf usb_role_switch
# Proves the PC side only, not the console's USB port.
#   bash ports/r36s-rk3326/rootfs/debian/test-usbhost-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
U=$HERE/overlay/usr/local/lib/nzeus/usbhost
T=${1:-$(mktemp -d /tmp/nzeus-usbhost-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

for f in usb-host-trial.sh usb-host-confirm.sh usb-host-off.sh; do
    ok "syntax: $f with dash" "dash -n '$U/$f'"
done
ok "console.conf names the RK3326 switch" "grep -q '^usb_role_switch = ff300000.usb-role-switch' '$HERE/overlay/etc/nzeus/console.conf'"

fresh() {
    rm -rf "$T/f"; mkdir -p "$T/f/role/ff300000.usb-role-switch" "$T/f/state"
    echo device > "$T/f/role/ff300000.usb-role-switch/role"
    echo "usb_role_switch = ff300000.usb-role-switch" > "$T/f/console.conf"
}
E() { env NZ_USBHOST_STATE="$T/f/state" NZ_CONSOLE_CONF="$T/f/console.conf" NZ_ROLEDIR="$T/f/role" \
          NZ_USBHOST_LIB="$U" NZ_ROLE_WAIT=2 "$@"; }
ROLE=$T/f/role/ff300000.usb-role-switch/role

fresh; out=$(E dash "$U/usb-host-trial.sh" 300); rc=$?
ok "trial: rc 0, USBHOST_TRIAL_STARTED, role host, state host-1" \
   "test $rc = 0 && echo \"\$out\" | grep -q USBHOST_TRIAL_STARTED && test \"\$(cat $ROLE)\" = host && test \"\$(cat $T/f/state/state)\" = host-1"
ok "trial: its copy is in the state folder (confirm/off run it)" "test -f '$T/f/state/usb-host-trial.sh'"
out=$(E dash "$U/usb-host-confirm.sh"); rc=$?
ok "confirm: USBHOST_CONFIRMED, state host-confirmed, still host" \
   "test $rc = 0 && echo \"\$out\" | grep -q USBHOST_CONFIRMED && test \"\$(cat $T/f/state/state)\" = host-confirmed && test \"\$(cat $ROLE)\" = host"
out=$(E dash "$U/usb-host-off.sh"); rc=$?
ok "off: USBHOST_OFF, role device, state device" \
   "test $rc = 0 && echo \"\$out\" | grep -q USBHOST_OFF && test \"\$(cat $ROLE)\" = device && test \"\$(cat $T/f/state/state)\" = device"

fresh; E dash "$U/usb-host-trial.sh" 1 > /dev/null; sleep 3
ok "safety net: not confirmed within 1 s -> back to device by itself" \
   "test \"\$(cat $ROLE)\" = device && test \"\$(cat $T/f/state/state)\" = device"

fresh; E dash "$U/usb-host-trial.sh" 300 > /dev/null; E dash "$U/usb-host-confirm.sh" > /dev/null
E dash "$T/f/state/usb-host-trial.sh" 1 > /dev/null 2>&1; sleep 2
ok "a confirmed host mode is not undone by an old timer" "test \"\$(cat $ROLE)\" = host"

fresh; rm -r "$T/f/role/ff300000.usb-role-switch"; out=$(E dash "$U/usb-host-trial.sh" 300); rc=$?
ok "no role switch: USBHOST_NO_ROLE_SWITCH, rc 1, never 'started'" \
   "test $rc = 1 && echo \"\$out\" | grep -q USBHOST_NO_ROLE_SWITCH && ! echo \"\$out\" | grep -q STARTED"

fresh; : > "$T/f/console.conf"; out=$(E dash "$U/usb-host-trial.sh" 300); rc=$?
ok "no usb_role_switch in console.conf: refused (no guessing)" "test $rc = 1 && echo \"\$out\" | grep -q USBHOST_NO_ROLE_SWITCH"

fresh; chmod 444 "$ROLE"; out=$(E dash "$U/usb-host-trial.sh" 300 2>&1); rc=$?; chmod 644 "$ROLE"
if test "$(id -u)" != 0; then
    ok "a switch that refuses host: USBHOST_FAILED, state failed, role device" \
       "test $rc = 1 && echo \"\$out\" | grep -q USBHOST_FAILED && test \"\$(cat $T/f/state/state)\" = failed && test \"\$(cat $ROLE)\" = device"
fi

out=$(E dash "$U/usb-host-confirm.sh"); rc=$?
ok "confirm without a trial in progress: refused" "test $rc = 1 && echo \"\$out\" | grep -q USBHOST_NOT_IN_TRIAL"

echo "== $pass passed, $fail failed"
test $fail = 0
