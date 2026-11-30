#!/bin/bash
# test-usbmtp-pc.sh - PC test of the file transfer over the USB cable (MTP,
# ports/r36s-hichip/usbmtp/usb-mtp.sh) WITHOUT the console, a card or a USB
# controller: FAKE configfs gadgets, a fake FunctionFS mount, a fake umtprd
# and a small stand-in for the kernel's "plug the gadget in" step that knows
# the board's limit (5 IN endpoints: network 2 + serial 2 + MTP 2 = 6 = refused).
# Runs every case with dash (Debian's sh) and, if installed, BusyBox ash.
#   1. PC mode: MTP goes into the plugged-in network gadget (RNDIS stays first,
#      the serial port steps aside); off puts the serial port back exactly
#   2. NCM gadget: the same with its own order
#   3. the config: exactly three storages (Games rw, Videos rw, SD card ro), nothing else
#   4. refusals: no network gadget, umtprd that does not start, a USB port that
#      refuses: always back exactly as before
#   5. host mode: off on an UNPLUGGED gadget (what usb-host-trial.sh does)
#   6. callers: nzeus-usbnet-boot (only with /etc/nzeus/mtp-at-boot) and
#      nzeus-usbmode.sh status (mtp=on|off)
# Proves the PC side only - NOT the kernel, the USB controller or Windows.
#   bash ports/r36s-hichip/usbmtp/tests/test-usbmtp-pc.sh
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
MTP=$HERE/../usb-mtp.sh
REPO=$(cd "$HERE/../../../.." && pwd)
BOOT=$REPO/ports/r36s-hichip/rootfs/debian/overlay/usr/local/sbin/nzeus-usbnet-boot
USBMODE=$REPO/core/deck-modern/nzeus-usbmode.sh
command -v dash > /dev/null || { echo "missing dash"; exit 2; }
T=$(mktemp -d /tmp/nzeus-usbmtp-test.XXXXXX)
pass=0; fail=0
ok() { if eval "$2"; then echo "PASS [$K] $1"; pass=$((pass + 1)); else echo "FAIL [$K] $1"; fail=$((fail + 1)); test -n "${out:-}" && echo "$out" | sed 's/^/  | /' | tail -n 8; fi; }

# ---- stand-ins (shared by every run)
B=$T/bin
mkdir -p "$B"
# mount -t functionfs -o no_disconnect=1 mtp DIR: the kernel makes ep0
cat > "$B/fake-mount" <<'EOF'
#!/bin/sh
echo "mount $*" >> "$F/calls"
for d; do :; done
test -d "$d" || exit 1
: > "$d/ep0"
EOF
cat > "$B/fake-umount" <<'EOF'
#!/bin/sh
echo "umount $*" >> "$F/calls"
rm -f "$1"/ep*
EOF
# umtprd -conf FILE: writes its descriptors (the kernel makes ep1..ep3), then serves
cat > "$B/fake-umtprd" <<'EOF'
#!/bin/sh
echo "umtprd $*" >> "$F/calls"
test "$1" = -conf && cp "$2" "$F/umtprd-seen.conf"
test -f "$F/umtprd-dies" && exit 1
: > "$F/ffs/ep1"; : > "$F/ffs/ep2"; : > "$F/ffs/ep3"
trap 'exit 0' TERM
while :; do sleep 1; done
EOF
# plug GADGET UDC: the kernel's side. Unplug needs a plugged gadget; plugging
# in counts the IN endpoints (each of rndis/ncm/acm/ffs needs 2, the board
# has 5) and an ffs function needs its umtprd to have written its descriptors.
cat > "$B/fake-plug" <<'EOF'
#!/bin/sh
g=$1; u=$2
if test -z "$u"; then
    test -n "$(cat "$g/UDC")" || exit 1
    : > "$g/UDC"; echo "unplug ${g##*/}" >> "$F/calls"; exit 0
fi
test -z "$(cat "$g/UDC")" || exit 1
n=0; order=
for l in "$g"/configs/c.1/*; do
    test -L "$l" || continue
    case "${l##*/}" in rndis.*|ncm.*|acm.*|ffs.*) n=$((n + 2)) ;; esac
    case "${l##*/}" in ffs.*) test -e "$F/ffs/ep1" || exit 1 ;; esac
done
test "$n" -le 5 || { echo "refused ${g##*/}: $n IN endpoints" >> "$F/calls"; exit 1; }
test -f "$F/refuse-ffs" && test -L "$g/configs/c.1/ffs.mtp" && exit 1
echo "$u" > "$g/UDC"; echo "plug ${g##*/}" >> "$F/calls"
EOF
# ln: the real one, and a note of which link was made when (the order of the
# functions in a gadget's config = the order their links were made)
cat > "$B/ln" <<'EOF'
#!/bin/sh
for last; do :; done
echo "+${last##*/}" >> "$F/lnlog"
exec /bin/ln "$@"
EOF
chmod 755 "$B"/*

# a fake console: rescue gadget (never to be touched) + a network gadget
# built like usbnet-up.sh does; MODE = rndis or ncm; PLUGGED = 1 or 0
new_console() {
    F=$T/$K-$1-$((n_console += 1))
    export F
    local g=$F/cfg/usb_gadget/nzeus_$1
    mkdir -p "$F/cfg/usb_gadget/nzeus_rescue/functions/acm.usb0" "$F/cfg/usb_gadget/nzeus_rescue/configs/c.1" \
             "$g/functions/acm.serial" "$g/functions/$1.net" "$g/configs/c.1" "$F/sdcard/nzeus" "$F/state" "$F/ffs" "$F/run"
    : > "$F/lnlog"
    PATH="$B:$PATH" ln -s "$F/cfg/usb_gadget/nzeus_rescue/functions/acm.usb0" "$F/cfg/usb_gadget/nzeus_rescue/configs/c.1/acm.usb0"
    : > "$F/cfg/usb_gadget/nzeus_rescue/UDC"
    if test "$1" = rndis; then
        PATH="$B:$PATH" ln -s "$g/functions/rndis.net" "$g/configs/c.1/rndis.net"
        PATH="$B:$PATH" ln -s "$g/functions/acm.serial" "$g/configs/c.1/acm.serial"
    else
        PATH="$B:$PATH" ln -s "$g/functions/acm.serial" "$g/configs/c.1/acm.serial"
        PATH="$B:$PATH" ln -s "$g/functions/ncm.net" "$g/configs/c.1/ncm.net"
    fi
    if test "$2" = 1; then echo musb-hdrc.0 > "$g/UDC"; else : > "$g/UDC"; fi
    : > "$F/calls"
    G=$g
}
# links of config c.1 now, in the order they were made (the last "+name" in lnlog)
links() {
    (cd "$1/configs/c.1" && for l in *; do
        test -L "$l" && echo "$(grep -n -x "+$l" "$F/lnlog" | tail -n 1 | cut -d: -f1) $l"
    done) | sort -n | while read -r n l; do printf '%s ' "$l"; done
}
run_mtp() {
    env -i PATH="$B:/usr/bin:/bin" F="$F" NZ_CONFIGFS="$F/cfg" NZ_USBMTP_STATE="$F/state" NZ_FFS_DIR="$F/ffs" \
        NZ_SDCARD="$F/sdcard" NZ_UMTPRD="$B/fake-umtprd" NZ_MOUNT="$B/fake-mount" NZ_UMOUNT="$B/fake-umount" \
        NZ_KMSG="$F/kmsg" NZ_UDC_PLUG="$B/fake-plug" NZ_MTP_WAIT=3 $SHELL_CMD "$MTP" "$@" 2>&1
}
daemon_alive() { p=$(cat "$F/state/pid" 2>/dev/null); test -n "$p" && kill -0 "$p" 2>/dev/null; }

SHELLS="dash"
command -v busybox > /dev/null && busybox sh -c 'exit 0' 2>/dev/null && SHELLS="$SHELLS busybox"
n_console=0
for K in $SHELLS; do
    if test "$K" = dash; then SHELL_CMD=dash; else SHELL_CMD="busybox sh"; fi
    echo "== shell: $K"

    # ---- 1. PC mode, RNDIS gadget plugged in
    new_console rndis 1
    out=$(run_mtp status)
    ok "status before: mtp=off" "test '$out' = mtp=off"
    out=$(run_mtp on)
    ok "on: MTP_ON" "echo '$out' | tail -n 1 | grep -q '^MTP_ON'"
    ok "on: RNDIS first, then MTP; the serial port steps aside (5 IN endpoints)" "test '$(links "$G")' = 'rndis.net ffs.mtp '"
    ok "on: the serial function itself is kept (only unlinked)" "test -d '$G/functions/acm.serial'"
    ok "on: unplugged, then plugged in again on the same controller" "grep -q '^unplug nzeus_rndis' '$F/calls' && test \"\$(cat '$G/UDC')\" = musb-hdrc.0"
    ok "on: FunctionFS mounted with no_disconnect=1 (umtprd stopping never unplugs the network)" "grep -q '^mount -t functionfs -o no_disconnect=1 mtp $F/ffs$' '$F/calls'"
    ok "on: umtprd started with the written config, still running" "grep -q '^umtprd -conf $F/state/umtprd.conf$' '$F/calls' && daemon_alive"
    ok "on: Games folders made: roms/<9 systems> + bios" "test \$(ls '$F/sdcard/nzeus/games/roms' | wc -l) = 9 && for s in psx nes gb gbc snes megadrive mastersystem gamegear sg1000; do test -d '$F/sdcard/nzeus/games/roms/'\$s || exit 1; done && test -d '$F/sdcard/nzeus/games/bios'"
    ok "on: the rescue gadget (COM9) is never touched" "test -z \"\$(cat '$F/cfg/usb_gadget/nzeus_rescue/UDC')\" && test \"\$(links '$F/cfg/usb_gadget/nzeus_rescue')\" = 'acm.usb0 ' && ! test -e '$F/cfg/usb_gadget/nzeus_rescue/functions/ffs.mtp'"
    out=$(run_mtp status)
    ok "status: mtp=on" "echo '$out' | head -n 1 | grep -qx mtp=on && echo '$out' | grep -qx mtp_gadget=nzeus_rndis"
    out=$(run_mtp on)
    ok "on again: MTP_ALREADY_ON, nothing replugged" "test '$out' = MTP_ALREADY_ON && test \$(grep -c '^unplug' '$F/calls') = 1"
    # the kernel would refuse network + serial + MTP together
    out=$(cd "$G/configs/c.1" && PATH="$B:$PATH" ln -s "$G/functions/acm.serial" acm.serial && $B/fake-plug "$G" "" && $B/fake-plug "$G" musb-hdrc.0; echo rc=$?)
    ok "the stand-in kernel refuses network + serial + MTP (6 IN endpoints)" "echo '$out' | grep -q 'rc=1' && grep -q 'refused nzeus_rndis: 6 IN endpoints' '$F/calls'"
    rm "$G/configs/c.1/acm.serial"; echo musb-hdrc.0 > "$G/UDC"
    out=$(run_mtp off)
    ok "off: MTP_OFF" "echo '$out' | tail -n 1 | grep -q '^MTP_OFF'"
    ok "off: RNDIS + serial port back, in the order Windows needs" "test '$(links "$G")' = 'rndis.net acm.serial '"
    ok "off: plugged in again, umtprd stopped, FunctionFS unmounted, ffs.mtp removed" "test \"\$(cat '$G/UDC')\" = musb-hdrc.0 && ! daemon_alive && grep -q '^umount $F/ffs' '$F/calls' && ! test -e '$F/ffs/ep0' && ! test -e '$G/functions/ffs.mtp'"
    out=$(run_mtp status)
    ok "status after off: mtp=off" "test '$out' = mtp=off"
    # umtprd stopped by itself: status says off; on starts it cleanly again
    out=$(run_mtp on); kill "$(cat "$F/state/pid")"; sleep 1.5
    out=$(run_mtp status)
    ok "umtprd gone: status mtp=off" "test '$out' = mtp=off"
    out=$(run_mtp on)
    ok "umtprd gone: on starts it again (clean off first), MTP back" "echo '$out' | tail -n 1 | grep -q '^MTP_ON' && test '$(links "$G")' = 'rndis.net ffs.mtp ' && daemon_alive"
    run_mtp off > /dev/null

    # ---- 2. NCM gadget
    new_console ncm 1
    out=$(run_mtp on)
    ok "ncm on: network + MTP" "echo '$out' | tail -n 1 | grep -q '^MTP_ON' && test '$(links "$G")' = 'ncm.net ffs.mtp '"
    out=$(run_mtp off)
    ok "ncm off: serial port first, then NCM (as usbnet-up.sh builds it)" "test '$(links "$G")' = 'acm.serial ncm.net ' && test \"\$(cat '$G/UDC')\" = musb-hdrc.0"

    # ---- 3. the config
    cf=$F/umtprd-seen.conf
    ok "config: exactly three storages" "test \$(grep -c '^storage' '$cf') = 3 && test \$(grep -v '^#' '$cf' | grep -c -i 'storage') = 3"
    ok "config: Videos = SD/nzeus/videos read-write (Media > Videos plays them)" "grep -qx 'storage \"$F/sdcard/nzeus/videos\" \"Videos\" \"rw\"' '$cf' && test -d '$F/sdcard/nzeus/videos'"
    ok "config: Games = SD/nzeus/games read-write" "grep -qx 'storage \"$F/sdcard/nzeus/games\" \"Games\" \"rw\"' '$cf'"
    ok "config: SD card = the whole card READ-ONLY (it holds the running system)" "grep -qx 'storage \"$F/sdcard\" \"SD card\" \"ro\"' '$cf'"
    ok "config: device name NZEUS Deck, FunctionFS paths, waits for the PC" "grep -qx 'product \"NZEUS Deck\"' '$cf' && grep -qx 'usb_functionfs_mode 0x1' '$cf' && grep -qx 'usb_dev_path \"$F/ffs/ep0\"' '$cf' && grep -qx 'wait 1' '$cf'"
    out=$(env -i PATH=/usr/bin:/bin NZ_USBMTP_STATE="$F/state" $SHELL_CMD "$MTP" config)
    ok "config on the console: /sdcard/nzeus/games + /sdcard/nzeus/videos (rw) and /sdcard (ro), /dev/ffs-mtp" "echo '$out' | grep -qx 'storage \"/sdcard/nzeus/games\" \"Games\" \"rw\"' && echo '$out' | grep -qx 'storage \"/sdcard\" \"SD card\" \"ro\"' && echo '$out' | grep -qx 'storage \"/sdcard/nzeus/videos\" \"Videos\" \"rw\"' && test \$(echo '$out' | grep -c '^storage') = 3 && echo '$out' | grep -qx 'usb_dev_path \"/dev/ffs-mtp/ep0\"'"

    # ---- 4. refusals
    new_console rndis 0
    out=$(run_mtp on); rc=$?
    ok "no network gadget plugged in (no PC yet): refused, nothing changed" "test $rc = 1 && echo '$out' | grep -q MTP_NEEDS_NETWORK && test '$(links "$G")' = 'rndis.net acm.serial ' && ! test -s '$F/calls'"
    new_console rndis 1
    : > "$F/umtprd-dies"
    out=$(run_mtp on); rc=$?
    ok "umtprd does not start: refused, network + serial untouched, FunctionFS cleaned up" "test $rc = 1 && echo '$out' | tail -n 1 | grep -q 'umtprd did not start' && test '$(links "$G")' = 'rndis.net acm.serial ' && test \"\$(cat '$G/UDC')\" = musb-hdrc.0 && ! grep -q unplug '$F/calls' && ! test -e '$F/ffs/ep0' && ! test -e '$G/functions/ffs.mtp'"
    new_console rndis 1
    : > "$F/refuse-ffs"
    out=$(run_mtp on); rc=$?
    ok "the USB port refuses MTP: back to RNDIS + serial, plugged in, umtprd stopped" "test $rc = 1 && echo '$out' | tail -n 1 | grep -q 'refused the file transfer' && test '$(links "$G")' = 'rndis.net acm.serial ' && test \"\$(cat '$G/UDC')\" = musb-hdrc.0 && ! daemon_alive && ! test -e '$G/functions/ffs.mtp'"
    new_console rndis 1
    out=$(env -i PATH="$B:/usr/bin:/bin" F="$F" NZ_CONFIGFS="$F/cfg" NZ_USBMTP_STATE="$F/state" NZ_FFS_DIR="$F/ffs" \
        NZ_SDCARD="$F/sdcard" NZ_UMTPRD="$F/no-such-umtprd" NZ_KMSG="$F/kmsg" NZ_UDC_PLUG="$B/fake-plug" $SHELL_CMD "$MTP" on 2>&1); rc=$?
    ok "umtprd missing: refused, nothing changed" "test $rc = 1 && echo '$out' | grep -q 'is missing' && ! test -s '$F/calls'"

    # ---- 5. host mode: usb-host-trial.sh unplugs the gadgets, then runs "off"
    new_console rndis 1
    run_mtp on > /dev/null
    : > "$G/UDC"
    out=$(run_mtp off)
    ok "off on an UNPLUGGED gadget: links back, NOT plugged in again, umtprd stopped" "echo '$out' | tail -n 1 | grep -q MTP_OFF && test '$(links "$G")' = 'rndis.net acm.serial ' && test -z \"\$(cat '$G/UDC')\" && ! daemon_alive && ! test -e '$G/functions/ffs.mtp'"
    ok "usb-host-trial.sh: runs 'usb-mtp.sh off' after unplugging, before taking the gadgets apart" \
       "awk '/unplugging \\\$g/ { u = NR } /sh \"\\\$MTP\" off/ { m = NR } /net_gadget_remove \"\\\$CFG/ { r = NR } END { exit !(u && m && r && u < m && m < r) }' '$REPO/ports/r36s-hichip/usbhost/usb-host-trial.sh'"

    # ---- 6. callers
    # nzeus-usbnet-boot: a stand-in usbnet-up that is confirmed at once
    new_console rndis 1
    mkdir -p "$F/usbnet" "$F/net/usb0/statistics" && echo 5 > "$F/net/usb0/statistics/rx_packets"
    cat > "$F/up" <<EOF
#!/bin/sh
case "\$1" in
    --confirm) echo net-rndis > "$F/usbnet/state"; exit 0 ;;
    *) echo waiting-1 > "$F/usbnet/state"; echo usb0 > "$F/usbnet/ifname"; exit 0 ;;
esac
EOF
    chmod 755 "$F/up"
    : > "$F/mtp-at-boot"
    boot() {
        env -i PATH="$B:/usr/bin:/bin" F="$F" NZ_FLAG="$F/usbnet-at-boot" NZ_USBNET_STATE="$F/usbnet" NZ_NETDIR="$F/net" \
            NZ_UP="$F/up" NZ_WAIT=5 NZ_MTP="$MTP" NZ_MTP_FLAG="$1" NZ_MTP_DELAY=0 \
            NZ_CONFIGFS="$F/cfg" NZ_USBMTP_STATE="$F/state" NZ_FFS_DIR="$F/ffs" NZ_SDCARD="$F/sdcard" \
            NZ_UMTPRD="$B/fake-umtprd" NZ_MOUNT="$B/fake-mount" NZ_UMOUNT="$B/fake-umount" NZ_KMSG="$F/kmsg" \
            NZ_UDC_PLUG="$B/fake-plug" NZ_MTP_WAIT=3 $SHELL_CMD "$BOOT" 2>&1
    }
    echo rndis > "$F/usbnet-at-boot"
    out=$(boot "$F/no-flag")
    ok "usbnet-boot without /etc/nzeus/mtp-at-boot: network only, MTP not started" "echo '$out' | grep -q 'network stays on' && echo '$out' | grep -q 'file transfer (MTP) off' && ! grep -q umtprd '$F/calls'"
    out=$(boot "$F/mtp-at-boot")
    ok "usbnet-boot with mtp-at-boot: once the PC uses the network, MTP goes on" "echo '$out' | grep -q 'network stays on' && echo '$out' | tail -n 1 | grep -q 'usbnet-boot: MTP_ON' && test '$(links "$G")' = 'rndis.net ffs.mtp '"
    # nzeus-usbmode.sh status (Settings > USB)
    mkdir -p "$F/role/18844000.usb-role-switch" "$F/udc/musb-hdrc.0" && echo device > "$F/role/18844000.usb-role-switch/role" && echo configured > "$F/udc/musb-hdrc.0/state"
    usbmode() {
        env -i PATH="$B:/usr/bin:/bin" F="$F" NZ_ROLEDIR="$F/role" NZ_CONFIGFS="$F/cfg" NZ_UDCDIR="$F/udc" NZ_SYSNET="$F/net" \
            NZ_USBMTP="$1" NZ_USBMTP_STATE="$F/state" $SHELL_CMD "$USBMODE" status 2>&1
    }
    out=$(usbmode "$MTP")
    ok "nzeus-usbmode.sh status: mode=pc ... mtp=on" "echo '$out' | grep -qx mode=pc && echo '$out' | grep -qx pc=connected && echo '$out' | grep -qx mtp=on"
    run_mtp off > /dev/null
    out=$(usbmode "$MTP")
    ok "nzeus-usbmode.sh status: mtp=off after off" "echo '$out' | grep -qx mtp=off"
    out=$(usbmode "$F/no-such-usb-mtp.sh")
    ok "nzeus-usbmode.sh status: mtp=off when the file transfer is not installed" "echo '$out' | grep -qx mtp=off"
done

# no stray stand-in processes
pkill -f "$B/fake-umtprd" 2>/dev/null
echo "usbmtp PC tests: $pass passed, $fail failed (folder $T)"
test "$fail" = 0
