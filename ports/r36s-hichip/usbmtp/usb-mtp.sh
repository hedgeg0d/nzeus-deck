#!/bin/sh
# usb-mtp.sh on|off|status|config - "copy games over the USB cable" for NZEUS Deck.
#
# In plain words: with the console plugged into a PC (PC connection mode),
# Windows shows a portable device "NZEUS Deck" (like a phone or camera) in
# This PC, with three drives:
#   Games    = /sdcard/nzeus/games  (roms/<system>, bios) - read-write
#   Videos   = /sdcard/nzeus/videos (Media > Videos)      - read-write
#   SD card  = /sdcard              (the whole card)       - READ-ONLY: the card
#              also holds the running system (nzeus/nzroot.img, nzdata.img),
#              which must never be deleted or overwritten while it runs.
# It is MTP (Media Transfer Protocol): the PC asks for files one by one and the
# console reads/writes them itself, so the card stays mounted and the console
# stays on. The card is NEVER handed to the PC as a whole disk (USB mass
# storage): the PC would then write the same file system the console runs from.
#
# How (ports/r36s-hichip/usbmtp/README.md):
#   umtprd (uMTP-Responder, static MIPS, /usr/local/sbin/umtprd) talks MTP
#   through FunctionFS: the kernel function "ffs.mtp" in the USB network
#   gadget that usbnet-up.sh made (nzeus_rndis, or nzeus_ncm). The board's USB
#   controller has 5 IN endpoints; network (2) + serial port (2) + MTP (2) = 6
#   do not fit, so while MTP is on it TAKES THE PLACE of the USB serial port
#   (acm.serial): network + files. "off" puts the serial port back.
#     rndis gadget: rndis.net, acm.serial          -> rndis.net, ffs.mtp
#     ncm gadget:   acm.serial, ncm.net            -> ncm.net, ffs.mtp
#   The FunctionFS is mounted with no_disconnect=1: if umtprd ever stops, the
#   network stays plugged in (only the files stop).
#   The plain rescue gadget (nzeus_rescue, COM9) is NEVER changed.
#
#   on      network gadget plugged in -> umtprd + ffs.mtp in place of the serial port
#   off     serial port back, umtprd stopped (also used before Devices/host mode)
#   status  mtp=on|off (+ details) for nzeus-usbmode.sh / Settings > USB
#   config  print the umtprd.conf that "on" uses
# Who calls it: nzeus-usbnet-boot once the PC uses the USB network (every start
# and every way back from Devices mode), and usb-host-trial.sh ("off") before
# host mode. Only if /etc/nzeus/mtp-at-boot exists (delete it = no files mode,
# the serial port stays). The last line printed says what happened.
#
# Works with dash and BusyBox ash; no '['. NZ_* variables: PC tests only.
CFG=${NZ_CONFIGFS:-/sys/kernel/config}/usb_gadget
STATE=${NZ_USBMTP_STATE:-/run/nzeus-usbmtp}
FFS=${NZ_FFS_DIR:-/dev/ffs-mtp}
SD=${NZ_SDCARD:-/sdcard}
UMTPRD=${NZ_UMTPRD:-/usr/local/sbin/umtprd}
MOUNT=${NZ_MOUNT:-mount}
UMOUNT=${NZ_UMOUNT:-umount}
KMSG=${NZ_KMSG:-/dev/kmsg}
WAIT=${NZ_MTP_WAIT:-10}
GAMES=$SD/nzeus/games
VIDEOS=$SD/nzeus/videos       # Media > Videos plays what is copied here (apps/nzeus-gui/app_media.c)
# the systems of Retro Games (installer/add-games.ps1, apps/nzeus-gui/nzapps.c)
SYSTEMS="psx nes gb gbc snes megadrive mastersystem gamegear sg1000"

say() {
    echo "usb-mtp: $*"
    echo "usb-mtp: $*" 2>/dev/null > "$KMSG"
}
# pid_alive PID: true only for a real, running process number (in BusyBox ash
# "kill -0 ''" would mean our own process group).
pid_alive() {
    case "$1" in ''|0|*[!0-9]*) return 1 ;; esac
    kill -0 "$1" 2>/dev/null
}
bound_to() { cat "$1/UDC" 2>/dev/null; }
# plug GADGET UDC: plug the gadget into the USB controller ("" = unplug).
# (NZ_UDC_PLUG: the PC test's stand-in for the kernel, which can refuse.)
plug() {
    if test -n "${NZ_UDC_PLUG:-}"; then $NZ_UDC_PLUG "$1" "$2"; else echo "$2" > "$1/UDC"; fi
}
unlink_cfs() { rm "$1" 2>/dev/null || unlink "$1" 2>/dev/null; }
daemon_pid() { cat "$STATE/pid" 2>/dev/null; }
# the network gadget that is plugged in now (empty = none)
net_gadget() {
    for g in "$CFG/nzeus_rndis" "$CFG/nzeus_ncm"; do
        test -n "$(bound_to "$g")" && { echo "$g"; return 0; }
    done
    return 0
}
# the umtprd.conf: exactly three storages, nothing else is shared
make_config() {
    cat <<EOF
# umtprd.conf - written by usb-mtp.sh (NZEUS Deck) at every start. Do not edit.
# Only these three folders are shared; "SD card" is read-only.
storage "$GAMES" "Games" "rw"
storage "$VIDEOS" "Videos" "rw"
storage "$SD" "SD card" "ro"
manufacturer "NZEUS LAB"
product "NZEUS Deck"
serial "NZEUS-DECK-MTP-01"
firmware_version "NZEUS Deck"
interface "MTP"
mtp_extensions "microsoft.com: 1.0;"
usb_class 0x6
usb_subclass 0x1
usb_protocol 0x1
usb_functionfs_mode 0x1
usb_dev_path "$FFS/ep0"
usb_epin_path "$FFS/ep1"
usb_epout_path "$FFS/ep2"
usb_epint_path "$FFS/ep3"
usb_max_packet_size 0x200
wait 1
loop_on_disconnect 0
show_hidden_files 0
sync_when_close 1
EOF
}

# link_order G WITH: the gadget's config c.1 holds its network function and
# either the serial port (WITH=acm) or the file transfer (WITH=mtp), in the
# order Windows needs. Only for an UNPLUGGED gadget.
link_order() {
    local g=$1 c=$1/configs/c.1 net
    if test -d "$g/functions/rndis.net"; then net=rndis.net; else net=ncm.net; fi
    unlink_cfs "$c/ffs.mtp"
    if test "$2" = mtp; then
        unlink_cfs "$c/acm.serial"
        test -L "$c/$net" || ln -s "$g/functions/$net" "$c/$net" || return 1
        ln -s "$g/functions/ffs.mtp" "$c/ffs.mtp" || return 1
    elif test "$net" = rndis.net; then
        # RNDIS first (Windows needs that), then the serial port
        test -L "$c/rndis.net" || ln -s "$g/functions/rndis.net" "$c/rndis.net" || return 1
        test -L "$c/acm.serial" || ln -s "$g/functions/acm.serial" "$c/acm.serial" || return 1
    else
        # NCM: the serial port first, as usbnet-up.sh builds it
        unlink_cfs "$c/ncm.net"
        test -L "$c/acm.serial" || ln -s "$g/functions/acm.serial" "$c/acm.serial" || return 1
        ln -s "$g/functions/ncm.net" "$c/ncm.net" || return 1
    fi
    return 0
}

# stop umtprd, unmount its FunctionFS, remove the function (never the gadget)
stop_daemon() {
    local pid n x
    pid=$(daemon_pid)
    if pid_alive "$pid"; then
        kill "$pid" 2>/dev/null
        n=0
        while pid_alive "$pid" && test "$n" -lt 5; do sleep 1; n=$((n + 1)); done
        pid_alive "$pid" && kill -9 "$pid" 2>/dev/null
    fi
    : > "$STATE/pid"
    test -e "$FFS/ep0" && { $UMOUNT "$FFS" 2>/dev/null || say "could not unmount $FFS"; }
    for x in "$CFG/nzeus_rndis" "$CFG/nzeus_ncm"; do
        test -d "$x/functions/ffs.mtp" && ! test -L "$x/configs/c.1/ffs.mtp" &&
            rmdir "$x/functions/ffs.mtp" 2>/dev/null
    done
    return 0
}

do_off() {
    local g udc
    for g in "$CFG/nzeus_rndis" "$CFG/nzeus_ncm"; do
        test -L "$g/configs/c.1/ffs.mtp" || continue
        udc=$(bound_to "$g")
        test -n "$udc" && { plug "$g" "" || { say "could not unplug ${g##*/}"; return 1; }; sleep 1; }
        link_order "$g" acm || say "could not put the serial port back into ${g##*/}"
        if test -n "$udc"; then
            plug "$g" "$udc" || { say "ERROR: ${g##*/} could not be plugged in again (power off and on)"; stop_daemon; return 1; }
        fi
        say "${g##*/}: serial port back in place of the file transfer"
    done
    stop_daemon
    echo off > "$STATE/state"
    echo "MTP_OFF"
    return 0
}

do_on() {
    local g udc n d
    g=$(net_gadget)
    if test -z "$g"; then
        echo "MTP_NEEDS_NETWORK: the USB network mode is not plugged in (no PC yet?): nothing changed"
        return 1
    fi
    if test -L "$g/configs/c.1/ffs.mtp" && pid_alive "$(daemon_pid)"; then
        echo "MTP_ALREADY_ON"
        return 0
    fi
    # half-on (umtprd stopped, function still in the gadget): start clean
    if test -L "$g/configs/c.1/ffs.mtp" || pid_alive "$(daemon_pid)"; then
        do_off > /dev/null
    fi
    test -x "$UMTPRD" || { echo "ERROR: $UMTPRD is missing: nothing changed"; return 1; }
    test -d "$SD" || { echo "ERROR: the SD card folder $SD is missing: nothing changed"; return 1; }
    test -d "$g/functions/acm.serial" || { echo "ERROR: ${g##*/} is not a gadget made by usbnet-up.sh: nothing changed"; return 1; }
    # the folders the PC sees in "Games" (made only if missing)
    for d in $SYSTEMS; do mkdir -p "$GAMES/roms/$d" || { echo "ERROR: cannot make $GAMES/roms/$d"; return 1; }; done
    mkdir -p "$GAMES/bios"
    mkdir -p "$VIDEOS" || { echo "ERROR: cannot make $VIDEOS"; return 1; }
    make_config > "$STATE/umtprd.conf" || { echo "ERROR: cannot write $STATE/umtprd.conf"; return 1; }
    # FunctionFS: the function first, then its file system, then umtprd writes
    # the MTP descriptors into ep0 (the kernel then makes ep1..ep3)
    if ! test -d "$g/functions/ffs.mtp"; then
        mkdir "$g/functions/ffs.mtp" || { echo "ERROR: this kernel has no FunctionFS (ffs) function: nothing changed"; return 1; }
    fi
    mkdir -p "$FFS"
    if ! test -e "$FFS/ep0"; then
        $MOUNT -t functionfs -o no_disconnect=1 mtp "$FFS" ||
            { stop_daemon; echo "ERROR: could not mount the FunctionFS on $FFS: nothing changed"; return 1; }
    fi
    setsid "$UMTPRD" -conf "$STATE/umtprd.conf" > "$STATE/umtprd.log" 2>&1 < /dev/null &
    echo "$!" > "$STATE/pid"
    n=0
    while ! test -e "$FFS/ep1"; do
        n=$((n + 1))
        if test "$n" -gt "$WAIT" || ! pid_alive "$(daemon_pid)"; then
            stop_daemon
            echo "ERROR: umtprd did not start (see $STATE/umtprd.log): nothing changed"
            return 1
        fi
        sleep 1
    done
    # swap: unplug, serial port out + MTP in, plug in again (the PC sees the
    # console come back with a network card and a portable device)
    udc=$(bound_to "$g")
    plug "$g" "" || { stop_daemon; echo "ERROR: could not unplug ${g##*/}: nothing changed"; return 1; }
    sleep 1
    if link_order "$g" mtp && plug "$g" "$udc"; then
        echo on > "$STATE/state"
        say "${g##*/} on $udc: network + files (MTP); the serial port is off until usb-mtp.sh off"
        echo "MTP_ON: on the PC, This PC shows NZEUS Deck (Games, SD card)"
        return 0
    fi
    # refused (e.g. not enough USB endpoints): back exactly as before
    say "${g##*/} with MTP was refused by $udc: back to network + serial port"
    plug "$g" "" 2>/dev/null
    link_order "$g" acm
    plug "$g" "$udc" || say "ERROR: ${g##*/} could not be plugged in again (power off and on)"
    stop_daemon
    echo off > "$STATE/state"
    echo "ERROR: the USB port refused the file transfer (network and serial port are back)"
    return 1
}

do_status() {
    local g
    g=$(net_gadget)
    if test -n "$g" && test -L "$g/configs/c.1/ffs.mtp" && pid_alive "$(daemon_pid)"; then
        echo "mtp=on"
        echo "mtp_gadget=${g##*/}"
        echo "mtp_pid=$(daemon_pid)"
    else
        echo "mtp=off"
    fi
    return 0
}

state_dir() { mkdir -p "$STATE" && chmod 700 "$STATE" || { echo "ERROR: cannot use $STATE"; exit 1; }; }
case "$1" in
    on)     state_dir; do_on ;;
    off)    state_dir; do_off ;;
    status) do_status ;;
    config) make_config ;;
    *)      echo "usage: usb-mtp.sh on|off|status|config"; exit 2 ;;
esac
