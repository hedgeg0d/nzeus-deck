#!/bin/sh
# usb-host-off.sh - back to the PC connection (USB device mode) on the RK3326
# console (same answers as the HiChip helper).
STATE=${NZ_USBHOST_STATE:-/run/nzeus-usbhost}   # (NZ_*: PC test only)
LIB=${NZ_USBHOST_LIB:-/usr/local/lib/nzeus/usbhost}
mkdir -p "$STATE" || exit 1
test -f "$STATE/usb-host-trial.sh" || cp "$LIB/usb-host-trial.sh" "$STATE/usb-host-trial.sh" || exit 1
sh "$STATE/usb-host-trial.sh" --off
