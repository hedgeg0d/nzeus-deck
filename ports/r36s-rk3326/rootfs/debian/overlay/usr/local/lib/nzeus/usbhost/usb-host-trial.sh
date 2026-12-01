#!/bin/sh
# usb-host-trial.sh [SECONDS] | --confirm | --off | --status
# USB "Devices" mode on the RK3326 console (R36S-V12): the same answers as the
# HiChip helpers, so core/deck-modern/nzeus-usbmode.sh (Settings > USB) works
# unchanged. Here it is simple: the dwc2 USB role switch (kernel board file:
# usb-role-switch, dr_mode otg, vbus-supply = otg_switch) does the work.
#   SECONDS (default 300): switch to host now; back to device after SECONDS
#                          unless --confirm comes first (a safety net)
#   --confirm   keep host mode (until --off or power-off)
#   --off       back to device mode (the PC connection)
#   --status    one line: the state
# State in /run/nzeus-usbhost/state: device | host-1 | host-confirmed | failed.
# SAFETY: host mode puts 5 V on the port. Never plug the PC in while in host mode.
# NZ_* variables: PC tests only.
STATE=${NZ_USBHOST_STATE:-/run/nzeus-usbhost}
CCONF=${NZ_CONSOLE_CONF:-/etc/nzeus/console.conf}
RSW=$(sed -n 's/^[[:space:]]*usb_role_switch[[:space:]]*=[[:space:]]*\([^[:space:]#]*\).*/\1/p' "$CCONF" 2>/dev/null | tail -n 1)
SW=${NZ_ROLEDIR:-/sys/class/usb_role}/${RSW:-none}
WAIT=${NZ_ROLE_WAIT:-10}

mkdir -p "$STATE" || exit 1
set_state() { echo "$1" > "$STATE/state"; }
get_state() { cat "$STATE/state" 2>/dev/null; }
role() { cat "$SW/role" 2>/dev/null; }
set_role() {   # set_role host|device: write it, wait until the kernel says so
    echo "$1" > "$SW/role" 2>/dev/null || return 1
    n=0
    while test "$(role)" != "$1" && test "$n" -lt "$WAIT"; do sleep 1; n=$((n + 1)); done
    test "$(role)" = "$1"
}

case "${1:-300}" in
    --confirm)
        case "$(get_state)" in
            host-*) set_state host-confirmed; echo "USBHOST_CONFIRMED" ;;
            *) echo "USBHOST_NOT_IN_TRIAL: state $(get_state)"; exit 1 ;;
        esac ;;
    --off)
        if set_role device; then set_state device; echo "USBHOST_OFF"
        else set_state failed; echo "USBHOST_OFF_FAILED: role is '$(role)'"; exit 1; fi ;;
    --status)
        echo "state=$(get_state) role=$(role)" ;;
    *[!0-9]*)
        echo "usage: usb-host-trial.sh [SECONDS] | --confirm | --off | --status"; exit 2 ;;
    *)
        secs=$1
        test -e "$SW/role" || { echo "USBHOST_NO_ROLE_SWITCH: $SW"; exit 1; }
        test "$(role)" = host && { set_state host-confirmed; echo "USBHOST_TRIAL_STARTED (already host)"; exit 0; }
        # the confirm/off helpers run this copy
        test "$0" = "$STATE/usb-host-trial.sh" || cp "$0" "$STATE/usb-host-trial.sh" 2>/dev/null
        set_state host-1
        if ! set_role host; then
            set_role device; set_state failed
            echo "USBHOST_FAILED: the role switch did not go to host (role '$(role)')"; exit 1
        fi
        # safety net: back to device mode unless confirmed in time
        ( sleep "$secs"
          if test "$(get_state)" = host-1; then echo device > "$SW/role" 2>/dev/null; set_state device; fi
        ) > /dev/null 2>&1 < /dev/null &
        echo "USBHOST_TRIAL_STARTED"
        ;;
esac
exit 0
