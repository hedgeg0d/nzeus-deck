#!/bin/sh
# usb-host-confirm.sh - keep USB Devices (host) mode on the RK3326 console:
# confirms the running usb-host-trial.sh (same answers as the HiChip helper).
STATE=${NZ_USBHOST_STATE:-/run/nzeus-usbhost}   # (NZ_*: PC test only)
test -f "$STATE/usb-host-trial.sh" || { echo 'USBHOST_NOT_STARTED: run usb-host-trial.sh first.'; exit 1; }
sh "$STATE/usb-host-trial.sh" --confirm || exit 1
sh "$STATE/usb-host-trial.sh" --status
