#!/bin/bash
# test-wifibt-pc.sh [WORK_DIR] - PC test of the Wi-Fi + Bluetooth dongle pieces
# for this console (LB-Link BL-WN650BT, RTL8821CU):
#   - the Deck's wifi-on.sh and nzeus-bt-up.sh find THIS console's USB role
#     switch from console.conf (usb_role_switch), and still the HiChip's when
#     console.conf has none
#   - apply-overlay installs nz-cdeject (arm64, sha256 checked) and the DHCP script
#   - the kernel fragment builds the dongle drivers in (no udev on this Debian)
# Proves the PC side only, not Wi-Fi or Bluetooth on the console.
#   bash ports/r36s-rk3326/rootfs/debian/test-wifibt-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../../.." && pwd)
DM=$REPO/core/deck-modern
T=${1:-$(mktemp -d /tmp/nzeus-wifibt-test.XXXXXX)}
mkdir -p "$T"
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

# a fake console: role switches (RK3326 + HiChip names), no wlan0, no hci0
F=$T/f
rm -rf "$F"; mkdir -p "$F/role/ff300000.usb-role-switch" "$F/role/18844000.usb-role-switch" "$F/net" "$F/usb"
echo host > "$F/role/ff300000.usb-role-switch/role"
echo device > "$F/role/18844000.usb-role-switch/role"
printf 'cpu_name = Rockchip RK3326\nusb_role_switch = ff300000.usb-role-switch\n' > "$F/rk.conf"
printf 'cpu_name = HiChip\n' > "$F/hichip.conf"
wifi() { NZ_CONSOLE_CONF=$F/$1 NZ_ROLEDIR=$F/role NZ_SYSNET=$F/net NZ_USBDEV=$F/usb NZ_WAIT_WLAN=0 \
         NZ_DECK_DIR=$F/deck NZ_OWNER_WIFI=$F/none sh "$DM/wifi-on.sh" 2>&1 | tail -n 1; }
bt()   { NZ_CONSOLE_CONF=$F/$1 NZ_ROLEDIR=$F/role WAIT_HCI=0 LOG=$F/bt.log PIDFILE=$F/bt.pid \
         sh "$DM/nzeus-bt-up.sh" 2>&1 | tail -n 1; }

ok "wifi-on: RK3326 conf -> its switch is host, goes on to look for wlan0" "wifi rk.conf | grep -q 'no Wi-Fi interface'"
ok "wifi-on: no switch name in conf -> HiChip switch (device here) -> asks for Devices" "wifi hichip.conf | grep -q 'switch Settings > USB to Devices first'"
ok "bt-up: RK3326 conf -> its switch is host, goes on to look for hci0" "bt rk.conf | grep -q 'no Bluetooth adapter'"
ok "bt-up: no switch name in conf -> HiChip switch -> asks for Devices" "bt hichip.conf | grep -q 'switch Settings > USB to Devices first'"
ok "wifi-on/bt-up/usbmode use the same lookup line" "test \"\$(grep -h '^RSW=' '$DM/wifi-on.sh' '$DM/nzeus-bt-up.sh' '$DM/nzeus-usbmode.sh' | sort -u | wc -l)\" = 1"
ok "no control characters in the changed scripts" "! LC_ALL=C grep -q '[[:cntrl:]]' <(tr -d '\t\n' < '$DM/wifi-on.sh') && ! LC_ALL=C grep -q '[[:cntrl:]]' <(tr -d '\t\n' < '$DM/nzeus-bt-up.sh')"
ok "this console's console.conf names its switch" "grep -q '^usb_role_switch = ff300000.usb-role-switch' '$HERE/overlay/etc/nzeus/console.conf'"

# apply-overlay into a fake root
R=$T/root
rm -rf "$R"; mkdir -p "$R/var/lib/dpkg"
# (apply-overlay's App Store step needs the image's package list: a tiny fake one)
printf 'Package: bash\nStatus: install ok installed\n' > "$R/var/lib/dpkg/status"
NZ_APPSTORE_UNTESTED=1 NZ_MODERN_BIN=$REPO/apps/frontend-modern/arm64/nzeus-modern sh "$HERE/apply-overlay.sh" "$R" > "$T/ov.log" 2>&1
ok "apply-overlay runs to the end" "grep -q 'apply-overlay: done' '$T/ov.log'"
ok "nz-cdeject installed = the checked arm64 build" "cmp '$R/usr/local/sbin/nz-cdeject' '$REPO/ports/r36s-rk3326/usbhost/nz-cdeject-arm64' && test -x '$R/usr/local/sbin/nz-cdeject'"
ok "nz-cdeject is static 64-bit ARM" "file '$R/usr/local/sbin/nz-cdeject' | grep -q 'ARM aarch64.*statically linked'"
ok "DHCP script installed (unchanged HiChip copy)" "cmp '$R/usr/local/lib/nzeus/usbhost/udhcpc.script' '$REPO/ports/r36s-hichip/usbhost/udhcpc.script' && test -x '$R/usr/local/lib/nzeus/usbhost/udhcpc.script'"
cp "$REPO/ports/r36s-rk3326/usbhost/nz-cdeject-arm64" "$T/cdej-good"
printf 'x' >> "$REPO/ports/r36s-rk3326/usbhost/nz-cdeject-arm64"
mkdir -p "$T/root2/var/lib/dpkg"; cp "$R/var/lib/dpkg/status" "$T/root2/var/lib/dpkg/"
NZ_APPSTORE_UNTESTED=1 NZ_MODERN_BIN=$REPO/apps/frontend-modern/arm64/nzeus-modern sh "$HERE/apply-overlay.sh" "$T/root2" > "$T/ov2.log" 2>&1
cp "$T/cdej-good" "$REPO/ports/r36s-rk3326/usbhost/nz-cdeject-arm64"
ok "a changed nz-cdeject-arm64 is refused" "grep -q 'nz-cdeject-arm64 does not match' '$T/ov2.log'"
ok "nz-cdeject-arm64 restored after the refusal test" "cd '$REPO/ports/r36s-rk3326/usbhost' && sha256sum -c --quiet SHA256SUMS"

# kernel fragment: dongle drivers built in
KF=$REPO/ports/r36s-rk3326/kernel/r36s-rk3326.config
for o in BT BT_HCIBTUSB BT_HCIBTUSB_RTL BT_RTL BT_HIDP UHID CFG80211 MAC80211 RTW88 RTW88_8821CU; do
    ok "kernel fragment: CONFIG_$o=y" "grep -qx 'CONFIG_$o=y' '$KF'"
done

echo "wifi/bt PC test: $pass passed, $fail failed"
test "$fail" = 0
