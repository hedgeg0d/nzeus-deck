#!/bin/sh
# Tests nzeus-turbo on the PC with a fake card, fake kernel command line and fake registers.
#   sh ports/r36s-hichip/rootfs/debian/test-nzeus-turbo.sh
# Needs only sh. Touches nothing outside a temp directory. (The start-up side, nzeus/mode read
# by the RAM disk, is tested in fatroot/test-fatroot-init.py.)
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
TOOL=$HERE/overlay/usr/local/sbin/nzeus-turbo
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = ok ]; then echo "PASS $1"; else echo "FAIL $1  ($3)"; fail=$((fail + 1)); fi; }
eq() { [ "$2" = "$3" ] && check "$1" ok || check "$1" bad "got '$2', want '$3'"; }

SD=$T/sd; RUN=$T/run
fresh() {   # a NZEUS card, a Normal start, a kernel with the mode note
    rm -rf "$SD" "$RUN"; mkdir -p "$SD/nzeus" "$RUN"
    echo "console=ttyS0 nzclk=900 nzmode=normal" > "$T/cmdline"
    echo 0x01000010 > "$T/reg"; : > "$T/ps"; rm -rf "$T/modectl"; : > "$T/modectl"
}
tool() {
    NZ_SDCARD=$SD NZ_RUN=$RUN NZ_CMDLINE=$T/cmdline NZ_MODECTL=$T/modectl NZ_DEVMEM="sh $T/devmem" \
    NZ_PS="cat $T/ps" NZ_BOOT_WAIT=${WAIT:-0} sh "$TOOL" "$@"
}
printf '#!/bin/sh\ncat "%s/reg"\n' "$T" > "$T/devmem"
mode_file() { cat "$SD/nzeus/mode" 2>/dev/null; }

# status in Normal: avp off, mode.conf written
fresh
eq status_normal "$(tool status | tr '\n' ' ')" "mode=normal avp=off "
eq mode_conf_normal "$(grep -v '^#' "$RUN/mode.conf" | tr -d ' ' | tr '\n' ' ')" "mode=normal avp_force=no avp=off "

# set turbo: the card's file and the kernel's note; the failed-start count and old marks are reset
fresh; echo 2 > "$SD/nzeus/turbo-boots"; echo 1 > "$SD/nzeus/mode-restart"; : > "$SD/nzeus/turbo-reverted"; echo x > "$RUN/reverted"
tool set turbo > /dev/null; eq set_turbo_rc "$?" "0"
eq set_turbo_card_file "$(mode_file)" "turbo"
eq set_turbo_kernel_note "$(cat "$T/modectl")" "set turbo"
eq set_resets_count "$(cat "$SD/nzeus/turbo-boots")" "0"
eq set_resets_restart_mark "$(cat "$SD/nzeus/mode-restart")" "0"
[ ! -e "$SD/nzeus/turbo-reverted" ] && [ ! -e "$RUN/reverted" ] && check set_clears_fall_back_message ok || check set_clears_fall_back_message bad "left"
[ ! -e "$SD/nzeus/mode.new" ] && check no_new_file_left ok || check no_new_file_left bad "mode.new"
tool set normal > /dev/null
eq set_normal_card_file "$(mode_file)" "normal"
eq set_normal_kernel_note "$(cat "$T/modectl")" "set normal"

# the kernel has no mode note (an old kernel): the card's file is still written, not an error
fresh; rm "$T/modectl"
tool set turbo > /dev/null 2>&1; eq old_kernel_set_rc "$?" "0"
eq old_kernel_card_file "$(mode_file)" "turbo"
# the kernel refuses the note: still written
fresh; rm "$T/modectl"; mkdir "$T/modectl"
tool set turbo > /dev/null 2>&1; eq note_refused_card_file "$(mode_file)" "turbo"

# not a NZEUS card, bad argument
fresh; rm -rf "$SD/nzeus"
tool set turbo > /dev/null 2>&1 && check no_nzeus_dir_refused bad "rc 0" || check no_nzeus_dir_refused ok
fresh; tool set warp > /dev/null 2>&1; eq bad_mode_rc "$?" "2"
eq bad_mode_card_untouched "$(mode_file)" ""

# status in Turbo: ready, stuck cases
fresh; echo "console=ttyS0 nofpu nzmode=turbo" > "$T/cmdline"
eq avp_ready "$(tool status | tr '\n' ' ')" "mode=turbo avp=ready "
eq mode_conf_turbo "$(grep -v '^#' "$RUN/mode.conf" | tr -d ' ' | tr '\n' ' ')" "mode=turbo avp_force=yes avp=ready "
echo 0x01000000 > "$T/reg"; eq avp_stuck_bit4 "$(tool status | tail -1)" "avp=stuck"
echo 0x01000012 > "$T/reg"; eq avp_left_running_is_stuck "$(tool status | tail -1)" "avp=stuck"
echo "nzeus-ps1" > "$T/ps"; eq avp_running_in_emulator_is_ready "$(tool status | tail -1)" "avp=ready"
: > "$T/ps"; echo 0x01000010 > "$T/reg"; echo "SCPU did not start" > "$RUN/avp-failed"
eq avp_failed_file_is_stuck "$(tool status | tail -1)" "avp=stuck"; rm "$RUN/avp-failed"
echo "console=ttyS0 nofpu" > "$T/cmdline"; eq old_kernel_nofpu_is_turbo "$(tool status | head -1)" "mode=turbo"

# boot: writes mode.conf, a Turbo start that lived long enough clears the failed-start count
fresh; echo "console=ttyS0 nofpu nzmode=turbo" > "$T/cmdline"; echo 1 > "$SD/nzeus/turbo-boots"
WAIT=0 tool boot; sleep 1
eq good_start_clears_count "$(cat "$SD/nzeus/turbo-boots")" "0"
eq boot_writes_mode_conf "$(grep '^mode' "$RUN/mode.conf" | tr -d ' ')" "mode=turbo"
fresh; echo "console=ttyS0 nofpu nzmode=turbo" > "$T/cmdline"; echo 2 > "$SD/nzeus/turbo-boots"
WAIT=30 tool boot; eq young_start_keeps_count "$(cat "$SD/nzeus/turbo-boots")" "2"
tool clean; eq clean_shutdown_clears_count "$(cat "$SD/nzeus/turbo-boots")" "0"

# fall back (done by the RAM disk) is reported once, by the Normal start after it
fresh; : > "$SD/nzeus/turbo-reverted"
WAIT=30 tool boot
[ -s "$RUN/reverted" ] && check reverted_message_after_fall_back ok || check reverted_message_after_fall_back bad "none"
[ ! -e "$SD/nzeus/turbo-reverted" ] && check reverted_flag_consumed ok || check reverted_flag_consumed bad "still there"
fresh; echo "console=ttyS0 nofpu nzmode=turbo" > "$T/cmdline"; : > "$SD/nzeus/turbo-reverted"
WAIT=30 tool boot
[ ! -e "$RUN/reverted" ] && check no_message_while_in_turbo ok || check no_message_while_in_turbo bad "shown in Turbo"

echo; [ $fail -eq 0 ] && echo "all passed" || echo "$fail FAILED"
exit $((fail != 0))
