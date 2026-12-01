#!/bin/sh
# nzeus-apps.sh status | plan NAME | install NAME | plan-remove NAME | remove NAME | repair | forget-lost
# The App Store's helper. It runs as root, because the Deck does. The App Store
# (apps/nzeus-gui/appstore.c) never builds an apt command line itself: it calls
# this script with ONE program name, and reads the lines it prints:
#
#   status        INSTALLED name (one per program the store installed; NEWER name
#                 too when an NZEUS app has a newer pinned version),
#                 OLD name (one the store installed that this list no longer has:
#                 it can still be removed), BROKEN (an install was interrupted). When no job is running it
#                 also forgets programs that were removed some other way (Terminal).
#                 LOST name: one a NEW SYSTEM took away (install.bat writes a fresh
#                 system image; see "a new system" below), for the store to offer
#                 again. Only names the lists still have, and not installed now.
#   plan NAME     DOWNLOAD kb, SPACE kb, EXTRA n   (no program is installed, but it is
#                 not free of side effects: it takes the lock, may set the clock, may
#                 download Debian's list of programs, and may print STEP lists)
#   install NAME  STEP lists|download|install, PROGRESS percent, DONE
#                 (a program, not a Python library, also gets a Home tile: home.txt)
#   plan-remove NAME  EXTRA n, ALSO name ... (what else a removal takes with it)
#   remove NAME   DONE (its Home tile goes too)
#   repair        DONE
#   forget-lost   DONE (the owner said "don't ask again": no more LOST lines)
#   any problem   one line "error <plain reason>", and exit status 1
#
# Safety rules (see docs/specs/2026-11-28-app-store-design.md, 6.4):
#   - a name must be a row of catalog.tsv AND only a-z 0-9 + . - (never starts
#     with "-"), or nothing is run;
#   - an install may not remove anything (apt runs with --no-remove), and may not need systemd, udev or dbus;
#   - only programs the store installed (installed.txt) can be removed, and never
#     one that is part of the system image (image-packages.txt); a repair never
#     removes one either;
#   - one job at a time (a lock), and never while the Update app is working;
#   - Debian's own signatures are always checked: no other source, no
#     "allow unauthenticated".
# NZEUS apps (programs not in Debian, spec section 13): a name in nzeus-apps.tsv
# is downloaded from its pinned GitHub release (the one for this console's
# processor type), checked against its SHA-256 and unpacked into a folder of
# its own (apt is not used); removing deletes that folder only. The contract
# for their developers: docs/GAMES-APPS.md.
# NZ_APPS_* change paths and programs (PC tests only). Works with dash and BusyBox ash.
export LC_ALL=C DEBIAN_FRONTEND=noninteractive APT_LISTCHANGES_FRONTEND=none
set -f                                            # no file-name patterns in text we split (apt's output, headers)
QUIET=                                            # set to 1 to hide STEP/PROGRESS lines
PATH="$PATH:/usr/local/sbin:/usr/sbin:/sbin"      # (nzeus-clock, dpkg: after any fake ones)

D=${NZ_DECK_DIR:-/tmp/nzeus-data/nzeus}           # NZEUS Deck's own folder (/data, kept)
APPDIR=$D/appstore
INSTALLED=$APPDIR/installed.txt                   # one program name per line
HOME_TILES=$APPDIR/home.txt                       # the Home pages' program tiles (the Deck reads it)
LOG=$APPDIR/last.log                              # everything apt printed
DRY=$APPDIR/dry-run.txt                           # the last dry run (what would be installed)
SIZES=$APPDIR/sizes.txt                           # apt's size answer for the last plan
STAMP=$APPDIR/lists-updated                       # touched after each good "apt-get update"
RC=$APPDIR/apt-exit.txt                           # apt's exit status (the pipe hides it)
CATALOG=${NZ_APPS_CATALOG:-/usr/local/lib/nzeus/appstore/catalog.tsv}
IMAGE_PKGS=${NZ_APPS_IMAGE_PKGS:-/usr/local/lib/nzeus/appstore/image-packages.txt}
LOCK=${NZ_APPS_LOCK:-/run/nzeus-apps.lock}
UPD_LOCK=${NZ_APPS_UPDATE_LOCK:-/run/nzeus-update.lock}
ROOTFS=${NZ_APPS_ROOT:-/}                         # where free space is measured
LISTS=${NZ_APPS_LISTS:-/var/lib/apt/lists}        # Debian's list of programs
SOURCES=${NZ_APPS_SOURCES:-/etc/apt/sources.list}
APTCONF=${NZ_APPS_APTCONF:-/etc/apt/apt.conf.d}
SWAPS=${NZ_APPS_SWAPS:-/proc/swaps}
ZRAM=${NZ_APPS_ZRAM:-/etc/init.d/nzeus-zram}
DPKG_UPDATES=${NZ_APPS_DPKG_UPDATES:-/var/lib/dpkg/updates}  # dpkg's journal (files 0000, 0001 ...)
ARCHIVES=${NZ_APPS_ARCHIVES:-/var/cache/apt/archives}         # the downloaded .deb files
PLANNED=$APPDIR/planned.txt                       # "NAME DL SP EX" from the last plan
GONE=$APPDIR/gone.txt                             # (status: programs removed some other way)
# A new system: install.bat writes a fresh system image (nzroot.img) but keeps
# the data image (nzdata.img = /data, where these files are). The programs apt
# put into the old image are gone then, while installed.txt still names them.
# The image's own name tag tells a new system from a removal in the Terminal.
SYSTEM_ID=${NZ_APPS_SYSTEM_ID:-/etc/nzeus-rootfs-release}  # (its NZEUS_ROOTFS_BUILT= line is new in every image)
SEEN_ID=$APPDIR/system-id.txt                     # the system the store saw last
REINSTALL=$APPDIR/reinstall.txt                   # programs a new system took away (offered again)
LOST=$APPDIR/lost.txt                             # (status: the ones found this time)
newsys=0                                          # (status: 1 = a new system since the last look)
NZAPPS_LIST=${NZ_APPS_NZAPPS:-/usr/local/lib/nzeus/appstore/nzeus-apps.tsv}   # NZEUS apps (section 13)
# This console's processor type, the way Debian names it: mipsel (the HiChip
# consoles) or arm64 (the RK3326 ones). An NZEUS app has one download per
# processor type; the store takes the one for this console. (The Deck's copy of
# this is CONSOLE_ARCH in apps/nzeus-gui/appstore.c: the program knows what it
# was built for.) Asked once here, because the functions below run in subshells.
ARCH=${NZ_APPS_ARCH:-$(dpkg --print-architecture 2>/dev/null)}
case "$ARCH" in
    ''|*[!a-z0-9]*)                               # (no answer from dpkg: ask the kernel)
        case "$(uname -m 2>/dev/null)" in
            mips*) ARCH=mipsel ;;
            aarch64|arm64) ARCH=arm64 ;;
            *) ARCH=unknown ;;
        esac ;;
esac
# Where NZEUS apps and games live (docs/GAMES-APPS.md; the Deck's copy of these
# is at the top of apps/nzeus-gui/nzapps.c: change both together)
GAMES_HOME=${NZ_APPS_GAMES_HOME:-$D/games}        # the Games app and players: GAMES_HOME/NAME
CORES_DIR=$GAMES_HOME/cores                       # cores: CORES_DIR/NAME
SAVES_DIR=$GAMES_HOME/saves                       # saves: SAVES_DIR/SYSTEM (ext4: safe on power loss)
SD_GAMES=${NZ_APPS_SD_GAMES:-/sdcard/nzeus/games} # on the card's big FAT partition:
ROMS_DIR=$SD_GAMES/roms                           #   the user's games: ROMS_DIR/SYSTEM
BIOS_DIR=$SD_GAMES/bios                           #   the user's BIOS files
NZAPP_DIR=${NZ_APPS_NZAPP_DIR:-/data/nzeus/nzapps}   # other NZEUS apps: NZAPP_DIR/NAME (and downloads)
NZAPP_MAX_KB=65536                                # an NZEUS app's download: at most 64 MB
NZAPP_UNPACKED_MAX_KB=262144                      # ... and 256 MB unpacked

SPARE_KB=51200                                    # always keep 50 MB free
LISTS_KB=53248                                    # Debian's list: about 52 MB on the card
OLD_DAYS=7                                        # the list is renewed after 7 days

say() { echo "$*"; }
fail() { echo "error $*"; exit 1; }

# ---------------------------------------------------------------- checks

# a name apt may be given: lower-case letters, digits, + . - ; not starting with - or .
valid_name() {
    case "$1" in ''|[!a-z0-9]*|*[!a-z0-9+.-]*) return 1 ;; *) return 0 ;; esac
}

# is it the first column of a catalog row? (whole-line, exact match: no patterns)
in_catalog() {
    cut -f1 "$CATALOG" 2>/dev/null | grep -Fxq -- "$1"
}

# the name must pass both checks before anything else happens
check_name() {
    test -n "$1" || fail "No program name given."
    valid_name "$1" || fail "That is not a program name."
    test -s "$CATALOG" || fail "The list of programs is missing."
    in_catalog "$1" || is_nzapp "$1" || fail "That program is not in the App Store list."
}

# for a removal: the name may also be one the store installed that a newer list
# no longer has (it must still be removable; check_remove does the other checks)
check_name_for_remove() {
    test -n "$1" || fail "No program name given."
    valid_name "$1" || fail "That is not a program name."
    test -s "$CATALOG" || fail "The list of programs is missing."
    in_catalog "$1" || is_nzapp "$1" || grep -Fxq -- "$1" "$INSTALLED" 2>/dev/null ||
        fail "That program is not in the App Store list."
}

# ---------------------------------------------------------------- lock

# One job at a time. If the owner is gone (power cut, kill -9), take the lock over.
# take_lock: 0 = we have it now, 1 = another job (or the Update app) has it
take_lock() {
    test ! -e "$UPD_LOCK" || return 1
    if ! mkdir "$LOCK" 2>/dev/null; then
        pid=$(cat "$LOCK/pid" 2>/dev/null)
        if test -n "$pid" && ! kill -0 "$pid" 2>/dev/null; then
            rm -f "$LOCK/pid"; rmdir "$LOCK" 2>/dev/null
        fi
        mkdir "$LOCK" 2>/dev/null || return 1
    fi
    trap 'drop_lock' 0
    trap 'exit 130' INT
    trap 'exit 143' TERM
    echo "$$" > "$LOCK/pid"
    return 0
}

drop_lock() {
    rm -f "$LOCK/pid"; rmdir "$LOCK" 2>/dev/null
}

# the lock for a job, or stop with a plain message
lock_apps() {
    take_lock || fail "Another install or update is running. Please wait until it is done."
    mkdir -p "$APPDIR" || fail "Cannot write to the nzeus folder."
    : > "$LOG"                                    # a fresh log for this job
}

# ---------------------------------------------------------------- numbers

# "1,234" "kB" -> kilobytes (apt prints B, kB, MB or GB, MB and GB with one decimal)
to_kb() {
    v=$(echo "$1" | tr -d ,)
    case "$v" in
        *.*) int=${v%%.*}; frac=${v#*.}; frac=${frac%"${frac#?}"} ;;
        *) int=$v; frac=0 ;;
    esac
    case "$2" in
        B) echo $(( (int + 1023) / 1024 )) ;;
        kB) echo $(( int + (frac > 0 ? 1 : 0) )) ;;
        MB) echo $(( int * 1024 + frac * 1024 / 10 )) ;;
        GB) echo $(( int * 1048576 + frac * 104858 )) ;;
        *) echo 0 ;;
    esac
}

# free kilobytes on the system (or on the file system of folder $1)
free_kb() {
    set -- $(df -kP "${1:-$ROOTFS}" 2>/dev/null | tail -n 1)
    case "$4" in ''|*[!0-9]*) echo 0 ;; *) echo "$4" ;; esac
}

# fail with "Not enough space: needs X MB, Y MB free." unless NEED_KB are free
need_space() {
    need_space_at "$ROOTFS" "$1"
}

need_space_at() {
    free=$(free_kb "$1")
    if test "$free" -lt "$2"; then
        fail "Not enough space: needs $(( ($2 + 1023) / 1024 )) MB, $(( free / 1024 )) MB free."
    fi
}

# ---------------------------------------------------------------- the network and the clock

# the first Debian address in sources.list
mirror_url() {
    line=$(grep -m 1 '^deb ' "$SOURCES" 2>/dev/null)
    for w in $line; do
        case "$w" in http://*|https://*) echo "${w%/}"; return ;; esac
    done
    echo "http://deb.debian.org/debian"
}

# read the "Date:" header of Debian's mirror ("Sat, 28 Nov 2026 10:00:00 GMT")
# into MY MM MD MT (2026 11 28 10:00:00). 1 = no usable Date line.
parse_mirror_date() {
    line=$(printf '%s\n' "$1" | tr -d '\r' | grep -i '^date:' | tail -n 1)
    set -- $line
    MD=$3; MY=$5; MT=$6
    case "$MD" in [0-9]|[0-9][0-9]) ;; *) return 1 ;; esac
    case "$MY" in [0-9][0-9][0-9][0-9]) ;; *) return 1 ;; esac
    case "$MT" in [0-9][0-9]:[0-9][0-9]:[0-9][0-9]) ;; *) return 1 ;; esac
    case "$4" in
        Jan) MM=01 ;; Feb) MM=02 ;; Mar) MM=03 ;; Apr) MM=04 ;; May) MM=05 ;; Jun) MM=06 ;;
        Jul) MM=07 ;; Aug) MM=08 ;; Sep) MM=09 ;; Oct) MM=10 ;; Nov) MM=11 ;; Dec) MM=12 ;;
        *) return 1 ;;
    esac
    case "$MD" in ?) MD=0$MD ;; esac
    return 0
}

# seconds since 1970 (UTC) for YEAR MONTH DAY HH:MM:SS, worked out here (no "date -d" needed):
# whole days since 1970 from the calendar date, then the time of day.
epoch_of() {
    awk -v y="$1" -v m="$2" -v d="$3" -v t="$4" 'BEGIN {
        split(t, a, ":"); y += 0; m += 0; d += 0
        if (m <= 2) { y -= 1; m += 12 }          # count the year from March
        era = int(y / 400); yoe = y - era * 400
        doy = int((153 * (m - 3) + 2) / 5) + d - 1
        doe = yoe * 365 + int(yoe / 4) - int(yoe / 100) + doy
        printf "%.0f\n", (era * 146097 + doe - 719468) * 86400 + a[1] * 3600 + a[2] * 60 + a[3]
    }'
}

# Debian's server must answer. apt refuses Debian's lists when the clock is
# behind them ("not valid yet"): a fresh card says 1970, and a console that was
# off can be hours out. So the clock is set from the mirror's own answer
# whenever it is more than 2 minutes off.
check_net_and_clock() {
    hdr=$(curl -sIfL -m 20 "$(mirror_url)/" 2>/dev/null) ||
        fail "No internet. Connect to Wi-Fi in Settings, then try again."
    if parse_mirror_date "$hdr"; then
        mirror_s=$(epoch_of "$MY" "$MM" "$MD" "$MT")
        now_s=$(date -u +%s 2>/dev/null)
        case "$now_s" in ''|*[!0-9]*) now_s=0 ;; esac
        off=$((mirror_s - now_s))
        test "$off" -lt 0 && off=$((0 - off))
        if test "$off" -gt 120; then
            date -u -s "$MY-$MM-$MD $MT" > /dev/null 2>&1 || fail "The clock is wrong and could not be set."
            nzeus-clock save > /dev/null 2>&1        # keep it for the next start (not vital)
        fi
        return 0
    fi
    # no usable Date from the mirror: only a clock older than the list is surely wrong
    built=$(sed -n '1s/.* built=\([0-9]*\)-\([0-9]*\)-\([0-9]*\).*/\1\2\3/p' "$CATALOG")
    now=$(date +%Y%m%d 2>/dev/null)
    case "$built" in [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]) ;; *) return 0 ;; esac
    case "$now" in ''|*[!0-9]*) now=0 ;; esac
    test "$now" -lt "$built" && fail "The clock is wrong and could not be set."
    return 0
}

# zram (compressed swap) on, so apt does not run out of memory
# (not when the owner switched it off: Settings > Compressed memory writes zram-off)
zram_on() {
    test -e "$D/zram-off" && return 0
    grep -q zram "$SWAPS" 2>/dev/null && return 0
    test -x "$ZRAM" && "$ZRAM" start > /dev/null 2>&1
    return 0
}

# ---------------------------------------------------------------- running apt

# Reads apt's status lines ("pmstatus:pkg:12.5:text", "dlstatus:1:40.0:text") and prints
# STEP / PROGRESS lines (unless QUIET is set). It always reads to the end.
progress() {
    step=""; last=""
    while IFS=: read -r kind a pct rest; do
        case "$kind" in
            dlstatus) want=download ;;
            pmstatus) want=install ;;
            *) continue ;;
        esac
        if test "$want" != "$step"; then
            step=$want; last=""
            test -n "$QUIET" || say "STEP $step"
        fi
        pct=${pct%%.*}
        case "$pct" in ''|*[!0-9]*) continue ;; esac
        if test "$pct" != "$last"; then
            last=$pct
            test -n "$QUIET" || say "PROGRESS $pct"
        fi
    done
}

# run_apt ARGS...: apt at low priority; its text goes to the log, its progress to us.
# The exit status is kept in a file because a pipe hides it.
run_apt() {
    rm -f "$RC"
    {
        nice -n 10 apt-get -y -o APT::Status-Fd=3 \
            -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold \
            "$@" 3>&1 >> "$LOG" 2>&1 < /dev/null
        echo "$?" > "$RC"
    } | progress
    code=$(cat "$RC" 2>/dev/null)
    test "$code" = 0
}

# one plain reason from what apt said
reason() {
    if grep -Eqi "Could not get lock|Unable to acquire the dpkg" "$LOG"; then
        echo "Another program is using the package manager. Close it and try again."
    elif grep -qi "dpkg was interrupted" "$LOG"; then
        echo "An earlier install was interrupted. Press {back}, then {accept} to repair it."   # (the store shows its buttons)
    elif grep -qi "No space left on device" "$LOG"; then
        echo "Not enough space on the card."
    elif grep -Eqi "Hash Sum mismatch|File has unexpected size|MD5Sum mismatch|Bad header" "$LOG"; then
        echo "A download was damaged. Try again."
    elif grep -Eqi "Could not resolve|Temporary failure|Failed to fetch|Unable to connect|Connection (failed|timed out)|Cannot initiate the connection|Not Found" "$LOG"; then
        echo "Debian's server did not answer. Try again later."
    elif grep -Eqi "Cannot allocate memory|Out of memory|Killed" "$LOG"; then
        echo "Not enough memory. Close other apps and try again."
    else
        echo "Something went wrong. Details are in nzeus/appstore/last.log."
    fi
}

# Debian moved bookworm to the archive: point sources.list at archive.debian.org
# (the same Debian, the same signing keys; never anywhere else)
switch_to_archive() {
    grep -q 'deb\.debian\.org' "$SOURCES" 2>/dev/null || return 1
    cp "$SOURCES" "$SOURCES.before-archive" 2>/dev/null
    sed -e 's#http://deb\.debian\.org/debian#http://archive.debian.org/debian#' \
        -e 's#http://security\.debian\.org/debian-security#http://archive.debian.org/debian-security#' \
        "$SOURCES" | grep -v -- '-updates' > "$SOURCES.new" &&
        mv -f "$SOURCES.new" "$SOURCES" || return 1
    mkdir -p "$APTCONF"
    echo 'Acquire::Check-Valid-Until "false";' > "$APTCONF/91nzeus-archive" || return 1
    return 0
}

# put sources.list back if the archive did not help either
undo_archive() {
    test -f "$SOURCES.before-archive" && mv -f "$SOURCES.before-archive" "$SOURCES"
    rm -f "$APTCONF/91nzeus-archive"
}

# Debian's list of programs: only when it is missing or older than OLD_DAYS
refresh_lists() {
    # apt stamps its list files with the SERVER's date (frozen for bookworm on mipsel),
    # so the age comes from our own stamp file, which we touch after each good update
    have=1
    find "$LISTS" -maxdepth 1 -name '*Packages*' 2>/dev/null | grep -q . || have=0
    if test "$have" = 1 && find "$STAMP" -mtime -$OLD_DAYS 2>/dev/null | grep -q .; then
        return 0
    fi
    extra=0
    test "$have" = 1 || extra=$LISTS_KB
    need_space $(( SPARE_KB + extra ))
    say "STEP lists"
    QUIET=1
    if ! run_apt update; then
        # "bookworm" gone from deb.debian.org? Then try the archive, once.
        # (only the "no Release file" message means that; a lone 404 is just a bad moment)
        if grep 'deb\.debian\.org' "$LOG" | grep -Eqi "does not have a Release file" &&
           switch_to_archive; then
            if ! run_apt update; then
                undo_archive
                QUIET=; fail "$(reason)"
            fi
        else
            QUIET=; fail "$(reason)"
        fi
    fi
    QUIET=
    touch "$STAMP"
}

# ---------------------------------------------------------------- dry runs

# dry_run ARGS...: apt-get -s ARGS; the text goes to DRY and the log; returns apt's status
dry_run() {
    nice -n 10 apt-get -s -y "$@" > "$DRY" 2>&1 < /dev/null
    code=$?
    cat "$DRY" >> "$LOG"
    return $code
}

# do_plan NAME [again]: get ready, dry-run the install, refuse anything unsafe, and
# set DL (kB to download), SP (kB more on the card) and EX (extra packages).
# "again" (the install right after its plan): the sizes the plan found are used,
# so apt's slow size question (about 20 seconds) is not asked twice.
do_plan() {
    ALREADY=0
    zram_on
    check_net_and_clock
    make_image_list
    refresh_lists
    dry_run install "$1"
    code=$?
    if grep -Eq '^Inst (systemd|systemd-sysv|udev|dbus|dbus-daemon|dbus-system-bus-common|libpam-systemd) ' "$DRY"; then
        fail "This program needs something that is blocked on this system. Nothing was installed."
    fi
    if grep -q '^Remv ' "$DRY"; then
        fail "Installing this would remove other programs, so it was not done."
    fi
    if test "$code" != 0; then
        if grep -Eqi "not going to be installed|unmet dependencies|held broken" "$DRY"; then
            fail "This program needs something that is blocked on this system. Nothing was installed."
        elif grep -qi "Unable to locate package" "$DRY"; then
            fail "Debian's list does not have this program."
        fi
        fail "$(reason)"
    fi
    n=$(grep -c '^Inst ' "$DRY")
    if test "$n" = 0; then
        # nothing to fetch: fine if the program is already on the system (it just
        # was not in our record: power cut, repair, or it came in as a dependency)
        is_installed "$1" || fail "Something went wrong. Details are in nzeus/appstore/last.log."
        ALREADY=1; DL=0; SP=0; EX=0
        return 0
    fi
    EX=$(( n - 1 ))
    if test "$2" = again && planned_sizes "$1"; then return 0; fi
    plan_sizes "$n"
}

# plan_sizes N: DL and SP for the N packages the dry run would install, from
# apt-cache's records of exactly those versions: Size (bytes of the .deb) and
# Installed-Size (KiB on the card). Never a real "apt-get install" (even with
# --assume-no, apt installs without asking when nothing extra comes in).
plan_sizes() {
    # "Inst ninvaders (0.1.1-4.1 Debian:12.15/oldstable [mipsel])" -> ninvaders=0.1.1-4.1
    # ("Inst libc6 [2.36-9] (2.36-9+deb12u14 ...)" is an upgrade: the new version)
    set -- $(sed -n 's/^Inst \([^ ]*\) \(\[[^]]*\] \)\{0,1\}(\([^ ]*\) .*/\1=\3/p' "$DRY")
    nice -n 10 apt-cache show --no-all-versions "$@" > "$SIZES" 2>&1 < /dev/null
    code=$?
    cat "$SIZES" >> "$LOG"
    test "$code" = 0 || fail "$(reason)"
    # packages, sizes found, KiB to download (rounded up), KiB on the card
    set -- $(awk '/^Package: / { p++ }
                  /^Size: / { s += $2; ns++ }
                  /^Installed-Size: / { i += $2; ni++ }
                  END { printf "%d %d %d %d %d\n", p, ns, ni, (s + 1023) / 1024, i }' "$SIZES")
    test "$1" = "$n" && test "$2" = "$n" && test "$3" = "$n" ||
        fail "Something went wrong. Details are in nzeus/appstore/last.log."
    DL=$4; SP=$5
}

# planned_sizes NAME: DL and SP from the last plan, if it was for NAME (0 = found)
planned_sizes() {
    test -f "$PLANNED" || return 1
    read -r pn pdl psp pex < "$PLANNED" || return 1
    test "$pn" = "$1" || return 1
    case "$pdl$psp" in ''|*[!0-9]*) return 1 ;; esac
    DL=$pdl; SP=$psp
    return 0
}

# An updated (not re-imaged) console has no image-packages.txt. Before the store
# has installed anything, everything on the system came with the image, so the
# list is written once from dpkg's own list (bare names, sorted). If it can't
# be written, removing stays refused, as before.
make_image_list() {
    test -s "$IMAGE_PKGS" && return 0
    test -e "$INSTALLED" && return 0              # too late: the store has installed things
    # (a list without dpkg and libc6 is not a real one: dpkg's list is damaged)
    dpkg-query -W -f='${Package} ${Status}\n' 2>/dev/null |
        sed -n 's/^\([^ ]*\) .* ok installed$/\1/p' | sort -u > "$IMAGE_PKGS.tmp" 2>/dev/null &&
        grep -qx dpkg "$IMAGE_PKGS.tmp" && grep -qx libc6 "$IMAGE_PKGS.tmp" &&
        mv -f "$IMAGE_PKGS.tmp" "$IMAGE_PKGS" ||
        rm -f "$IMAGE_PKGS.tmp" 2>/dev/null
    return 0
}

# dpkg's word for a package, in ST: "install ok installed", "deinstall ok
# config-files", ... and dpkg-query's exit status in QRC: 0 = it knows the
# package, 1 = it does not (ST is ""), anything else = it failed (no answer)
pkg_status() {
    ST=$(dpkg-query -W -f='${Status}' "$1" 2>/dev/null)
    QRC=$?
}

# is the package on the system? (dpkg's own word for it)
is_installed() {
    pkg_status "$1"
    test "$QRC" = 0 && test "$ST" = "install ok installed"
}

# image_hit FILE: does FILE (package names, one per line) name a part of the
# system image? 0 = yes, 1 = no, 2 = the lists can't be read (callers refuse)
image_hit() {
    test -s "$1" || return 1                      # nothing in it
    test -s "$IMAGE_PKGS" || return 2
    grep -Fxq -f "$IMAGE_PKGS" "$1"
    case $? in 0) return 0 ;; 1) return 1 ;; *) return 2 ;; esac
}

# was an install or removal cut off? (dpkg --audit, or journal files that dpkg
# leaves in its updates folder: then apt says "dpkg was interrupted")
dpkg_broken() {
    test -n "$(dpkg --audit 2>/dev/null)" && return 0
    ls -A "$DPKG_UPDATES" 2>/dev/null | grep -q '^[0-9][0-9]*$'
}

# record NAME in installed.txt once (temp file + rename: never half-written).
# It is installed again, so it comes off the list a new system took away.
record_installed() {
    lost_forget "$1"
    grep -Fxq -- "$1" "$INSTALLED" 2>/dev/null && return 0
    { cat "$INSTALLED" 2>/dev/null; echo "$1"; } > "$INSTALLED.tmp" && mv -f "$INSTALLED.tmp" "$INSTALLED"
}

# forget the names listed in file $1 (one per line) in installed.txt
forget_installed() {
    test -f "$INSTALLED" || return 0
    grep -Fxv -f "$1" "$INSTALLED" > "$INSTALLED.tmp"
    # (grep: 0 = some left, 1 = none left, 2 = it failed: then keep the old file)
    if test $? -le 1; then mv -f "$INSTALLED.tmp" "$INSTALLED"; else rm -f "$INSTALLED.tmp"; fi
}

# ---------------------------------------------------------------- a new system

# the system image's name tag: its NZEUS_ROOTFS_BUILT= line ("" = can't tell)
system_id() {
    grep -m 1 '^NZEUS_ROOTFS_BUILT=' "$SYSTEM_ID" 2>/dev/null
}

# Is this another system image than the one the store saw last? A store that
# never noted one (made by an older version of this helper) counts as new too:
# then missing programs are offered again rather than forgotten (the owner can
# still say no). A system without a name tag is never new.
is_new_system() {
    now=$(system_id)
    test -n "$now" || return 1
    test "$(cat "$SEEN_ID" 2>/dev/null)" != "$now"
}

# note this system as the one the store has seen (temp file + rename)
remember_system() {
    now=$(system_id)
    test -n "$now" || return 0
    echo "$now" > "$SEEN_ID.tmp" && mv -f "$SEEN_ID.tmp" "$SEEN_ID"
}

# add the names in file $1 to reinstall.txt, each once, in order (temp file +
# rename; a reinstall.txt that can't be read is left alone)
lost_add() {
    if ( if test -e "$REINSTALL"; then cat "$REINSTALL" || exit 1; fi; cat "$1" ) > "$REINSTALL.all" &&
       awk 'NF && !seen[$0]++' "$REINSTALL.all" > "$REINSTALL.tmp"; then
        mv -f "$REINSTALL.tmp" "$REINSTALL"
    else
        rm -f "$REINSTALL.tmp"
    fi
    rm -f "$REINSTALL.all"
}

# status: NAME is not on the system any more. After a new system it is kept
# for the offer (LOST); otherwise it was removed some other way (GONE: forgotten)
went_away() {
    if test "$newsys" = 1; then echo "$1" >> "$LOST"; else echo "$1" >> "$GONE"; fi
}

# take NAME off reinstall.txt (it is installed again)
lost_forget() {
    grep -Fxq -- "$1" "$REINSTALL" 2>/dev/null || return 0
    grep -Fxv -- "$1" "$REINSTALL" > "$REINSTALL.tmp"
    # (grep: 0 = some left, 1 = none left, 2 = it failed: then keep the old file)
    case $? in
        0) mv -f "$REINSTALL.tmp" "$REINSTALL" ;;
        1) rm -f "$REINSTALL.tmp" "$REINSTALL" ;;
        *) rm -f "$REINSTALL.tmp" ;;
    esac
}

# is NAME a program (kind "prog" in the catalog), not a Python library?
is_program() {
    cut -f1,3 "$CATALOG" 2>/dev/null | grep -Fxq -- "$(printf "%s\tprog" "$1")" || is_nzapp "$1"
}

# give program NAME a Home tile: add it to home.txt once (temp file + rename:
# never half-written; a home.txt that can't be read is left alone)
home_add() {
    is_program "$1" || return 0
    grep -Fxq -- "$1" "$HOME_TILES" 2>/dev/null && return 0
    if ( if test -e "$HOME_TILES"; then cat "$HOME_TILES" || exit 1; fi; echo "$1" ) > "$HOME_TILES.tmp"; then
        mv -f "$HOME_TILES.tmp" "$HOME_TILES"
    else
        rm -f "$HOME_TILES.tmp"
    fi
}

# take the names listed in file $1 off home.txt
home_forget() {
    test -f "$HOME_TILES" || return 0
    grep -Fxv -f "$1" "$HOME_TILES" > "$HOME_TILES.tmp"
    if test $? -le 1; then mv -f "$HOME_TILES.tmp" "$HOME_TILES"; else rm -f "$HOME_TILES.tmp"; fi
}

# check_remove NAME: may the store remove NAME? Dry-runs the removal and writes
# what apt would remove to removing.txt (never a part of the system image)
check_remove() {
    grep -Fxq -- "$1" "$INSTALLED" 2>/dev/null || fail "That program was not installed from the App Store."
    test -s "$IMAGE_PKGS" || fail "The list of system programs is missing."
    lock_apps
    zram_on
    dry_run remove "$1" || fail "$(reason)"
    sed -n 's/^Remv \([^ ]*\).*/\1/p' "$DRY" > "$APPDIR/removing.txt"
    image_hit "$APPDIR/removing.txt"
    case $? in
        1) ;;
        0) fail "Removing this would break the system, so it was not done." ;;
        *) fail "The list of system programs can't be read, so nothing was removed." ;;
    esac
}

# ---------------------------------------------------------------- NZEUS apps
# Programs that are not in Debian, from a release on their developer's GitHub
# (spec section 13, the contract: docs/GAMES-APPS.md). nzeus-apps.tsv pins each
# one: version, address, SHA-256. apt and dpkg never see them. Each lives in a
# folder of its own (nzapp_target), so removing one deletes only that folder:
# never the user's games, BIOS files or saves.

# The row of nzeus-apps.tsv for NAME on THIS console (tab-separated, without
# the processor column), or nothing. Two shapes of the list:
#   "#nzeus-apps 1": name category version ... (every row is a mipsel download)
#   "#nzeus-apps 2": name ARCH category version ... where ARCH is mipsel, arm64
#                    or all (a download that runs on every console, e.g. a script)
# The row for this console's ARCH is taken, else the "all" one. A name with
# more than one row that fits is a damaged list: nothing is printed then.
nzapp_row() {
    test -s "$NZAPPS_LIST" || return 0
    awk -F '\t' -v n="$1" -v a="$ARCH" '
        NR == 1 {
            if ($0 ~ /^#nzeus-apps 1([ \r]|$)/) v = 1
            else if ($0 ~ /^#nzeus-apps 2([ \r]|$)/) v = 2
            else exit                             # (not a list we know: no NZEUS apps)
            next
        }
        $1 != n { next }
        v == 1 { if (a == "mipsel") { row = $0; hits++ }; next }
        $2 == a || $2 == "all" {
            row = $1                              # (the row without its processor column)
            for (i = 3; i <= NF; i++) row = row "\t" $i
            hits++
        }
        END { if (hits == 1) print row }' "$NZAPPS_LIST"
}

# elf_fits FILE: 0 = FILE is not a program file (a script, a picture ...), or a
# program made for this console's processor; 1 = a program for another one
# (it could never run here). The first 20 bytes of an ELF file say what it is:
# 32 or 64 bit (byte 5), little-endian (byte 6) and the processor (bytes 19-20).
elf_fits() {
    h=$(od -An -tx1 -N20 "$1" 2>/dev/null | tr -d ' \n')
    case "$h" in 7f454c46*) ;; *) return 0 ;; esac
    case "$ARCH" in
        mipsel) want=7f454c460101; machine=0800 ;;    # 32-bit, little-endian, MIPS (8)
        arm64) want=7f454c460201; machine=b700 ;;     # 64-bit, little-endian, AArch64 (183)
        *) return 1 ;;
    esac
    case "$h" in "$want"*) ;; *) return 1 ;; esac
    test "$(echo "$h" | cut -c37-40)" = "$machine"
}

is_nzapp() {
    test -n "$(nzapp_row "$1")"
}

# where an app of TYPE goes: the Games app and players GAMES_HOME/NAME, cores
# CORES_DIR/NAME, anything else NZAPP_DIR/NAME
nzapp_target() {
    case "$1" in
        hub|player) echo "$GAMES_HOME/$2" ;;
        core) echo "$CORES_DIR/$2" ;;
        *) echo "$NZAPP_DIR/$2" ;;
    esac
}

# the folder NAME is installed in (one of the three), or nothing
nzapp_home() {
    for d in "$GAMES_HOME/$1" "$CORES_DIR/$1" "$NZAPP_DIR/$1"; do
        if test -f "$d/nzeus-app.txt"; then echo "$d"; return 0; fi
    done
}

# is NAME an NZEUS app that is on this console?
has_nzapp_dir() {
    test -n "$(nzapp_home "$1")"
}

# the row's fields into A_VER A_KB A_URL A_SHA; 1 = a damaged row (never used then)
nzapp_fields() {
    case "$1" in cores|saves|roms|bios) return 1 ;; esac      # (the games folders' own names)
    row=$(nzapp_row "$1")
    test -n "$row" || return 1
    old_ifs=$IFS
    IFS='	'                                        # (a tab: empty fields would vanish, so 9 = none is empty)
    set -- $row
    IFS=$old_ifs
    test $# = 9 || test $# = 10 || return 1          # (the 10th, parts, is for the store's page only)
    A_VER=$3; A_KB=$4; A_URL=$5; A_SHA=$6
    case "$A_KB" in ''|*[!0-9]*) return 1 ;; esac
    case "$A_VER" in ''|*[!A-Za-z0-9.+~-]*) return 1 ;; esac
    case "$A_SHA" in *[!0-9a-f]*) return 1 ;; esac
    test "${#A_SHA}" = 64 || return 1
    # a release file on GitHub, exactly: never a branch, never "latest", never anywhere else
    printf '%s\n' "$A_URL" |
        grep -Eq '^https://github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/releases/download/[A-Za-z0-9_.+-]+/[A-Za-z0-9_.+-]+$' ||
        return 1
    case "$A_URL" in */../*|*/..|*/./*) return 1 ;; esac
    return 0
}

# the value of KEY in an app's nzeus-app.txt ("key=value" lines), first one only
manifest_value() {
    sed -n "s/^$2=//p" "$1" 2>/dev/null | head -n 1 | tr -d '\r'
}

# the folders must be real folder paths (things are deleted in them)
nzapp_dir_ok() {
    for d in "$NZAPP_DIR" "$GAMES_HOME" "$SD_GAMES"; do
        case "$d" in /*/*) ;; *) fail "The NZEUS apps folder is wrong." ;; esac
        case "$d" in *..*) fail "The NZEUS apps folder is wrong." ;; esac
    done
}

# plan for an NZEUS app: GitHub must answer, and there must be room on its card
nzapp_plan() {
    nzapp_fields "$1" || fail "The list of NZEUS apps is damaged."
    in_catalog "$1" && fail "The list of NZEUS apps is damaged."
    nzapp_dir_ok
    test "$A_KB" -le "$NZAPP_MAX_KB" || fail "This app is too big for the App Store."
    check_net_and_clock                            # (a clock in 1970 fails GitHub's HTTPS)
    curl -sIfL -m 20 "https://github.com/" > /dev/null 2>&1 ||
        fail "GitHub did not answer. Try again later."
    mkdir -p "$NZAPP_DIR" || fail "Cannot write to the nzeus folder."
    need_space_at "$NZAPP_DIR" $(( A_KB * 2 + SPARE_KB ))
    DL=$A_KB; SP=$A_KB; EX=0
}

# stop the install: nothing of it is left behind
nzapp_bad() {
    rm -rf "$NZAPP_DIR/.new-$NAME"
    rm -f "$NZAPP_DIR/.download" "$APPDIR/nzapp-names.txt" "$APPDIR/nzapp-list.txt"
    fail "$*"
}

# a short note in a folder for the user's own files (never over one already there)
folder_note() {
    mkdir -p "$1" 2>/dev/null || return 0
    test -e "$1/$2" || printf '%s\n' "$3" "The App Store never downloads games or BIOS files." > "$1/$2" 2>/dev/null
    return 0
}

nzapp_install() {
    NAME=$1
    nzapp_plan "$NAME"
    dl="$NZAPP_DIR/.download"
    new="$NZAPP_DIR/.new-$NAME"
    old="$NZAPP_DIR/.old-$NAME"
    rm -rf "$new" "$old"
    rm -f "$dl"
    say "STEP download"
    say "PROGRESS 0"
    nice -n 10 curl -sSfL -m 900 --max-filesize $(( NZAPP_MAX_KB * 1024 )) -o "$dl" "$A_URL" >> "$LOG" 2>&1 ||
        nzapp_bad "The download did not work. Try again later."
    size=$(wc -c < "$dl" 2>/dev/null | tr -d ' ')
    case "$size" in ''|*[!0-9]*) nzapp_bad "The download did not work. Try again later." ;; esac
    test "$size" -le $(( NZAPP_MAX_KB * 1024 )) || nzapp_bad "The download is too big, so it was not installed."
    set -- $(sha256sum "$dl" 2>/dev/null)
    test "$1" = "$A_SHA" ||
        nzapp_bad "The download is not the version that was tested, so it was not installed."
    say "PROGRESS 50"
    say "STEP install"
    # the archive: only plain files and folders (no links, no devices), safe names,
    # not too big when unpacked
    tar -tvzf "$dl" > "$APPDIR/nzapp-list.txt" 2>> "$LOG" || nzapp_bad "The download is damaged."
    tar -tzf "$dl" > "$APPDIR/nzapp-names.txt" 2>> "$LOG" || nzapp_bad "The download is damaged."
    awk -v max=$(( NZAPP_UNPACKED_MAX_KB * 1024 )) '
        { t = substr($1, 1, 1); if (t != "-" && t != "d") bad = 1; total += $3 }
        END { exit (bad || total > max) ? 1 : 0 }' "$APPDIR/nzapp-list.txt" ||
        nzapp_bad "This app's files are not safe to install, so it was not installed."
    if grep -Eq '^/|(^|/)\.\.(/|$)' "$APPDIR/nzapp-names.txt"; then
        nzapp_bad "This app's files are not safe to install, so it was not installed."
    fi
    mkdir "$new" || nzapp_bad "Cannot write to the nzeus folder."
    tar -xzf "$dl" -C "$new" --no-same-owner --no-same-permissions >> "$LOG" 2>&1 ||
        nzapp_bad "The app could not be unpacked. Is the card full?"
    rm -f "$dl" "$APPDIR/nzapp-list.txt" "$APPDIR/nzapp-names.txt"
    # its own description must match the pinned row, and say what it is
    m="$new/nzeus-app.txt"
    test -f "$m" || nzapp_bad "This is not an NZEUS app, so it was not installed."
    test "$(manifest_value "$m" name)" = "$NAME" && test "$(manifest_value "$m" version)" = "$A_VER" ||
        nzapp_bad "The app's own description does not match the App Store list, so it was not installed."
    damaged="The app's own description is damaged, so it was not installed."
    type=$(manifest_value "$m" type)
    case "$type" in '') type=app ;; hub|player|core|app) ;; *) nzapp_bad "$damaged" ;; esac
    system=$(manifest_value "$m" system)
    case "$system" in *[!a-z0-9]*) nzapp_bad "$damaged" ;; esac
    run=$(manifest_value "$m" run)
    prog=${run%% *}
    case "$prog" in /*|*..*) nzapp_bad "$damaged" ;; esac
    if test "$type" != core; then                 # (a core is loaded by the Games app: no program of its own)
        test -n "$prog" || nzapp_bad "$damaged"
        test -f "$new/$prog" || nzapp_bad "The app's program is missing, so it was not installed."
    fi
    # every program file in it (the program, a core's library) must be made for
    # this console's processor: a download pinned to the wrong row never runs
    wrong=$(find "$new" -type f | while IFS= read -r f; do elf_fits "$f" || { echo x; break; }; done)
    test -z "$wrong" ||
        nzapp_bad "This app is made for another kind of console, so it was not installed."
    # nothing in it runs except its own program (and nothing is set-user-ID)
    find "$new" -type f -exec chmod 644 {} \; 2>/dev/null
    find "$new" -type d -exec chmod 755 {} \; 2>/dev/null
    if test -n "$prog" && test -f "$new/$prog"; then
        chmod 755 "$new/$prog" || nzapp_bad "Cannot write to the nzeus folder."
    fi
    # the old version (an update; it may have lived somewhere else) goes only once
    # the new one is ready
    target=$(nzapp_target "$type" "$NAME")
    was=$(nzapp_home "$NAME")
    if test -n "$was"; then
        mv "$was" "$old" || nzapp_bad "Cannot write to the nzeus folder."
    fi
    mkdir -p "${target%/*}"
    if ! mv "$new" "$target"; then
        test -n "$was" && test -d "$old" && mv "$old" "$was"
        nzapp_bad "Cannot write to the nzeus folder."
    fi
    rm -rf "$old"
    # the folders for the user's own files (never filled, never deleted by the store):
    # games on the card's big partition, BIOS files beside them, saves on /data
    if test "$type" = hub || test -n "$system"; then
        folder_note "$BIOS_DIR" "PUT-BIOS-FILES-HERE.txt" "Copy your own BIOS files here, if a game system needs one."
        mkdir -p "$SAVES_DIR" 2>/dev/null
    fi
    if test -n "$system"; then
        folder_note "$ROMS_DIR/$system" "PUT-YOUR-GAMES-HERE.txt" "Copy your own $system games here (with a USB cable or the Files app)."
        mkdir -p "$SAVES_DIR/$system" 2>/dev/null
    fi
    sync
    record_installed "$NAME"
    # a Home tile for the Games app and other apps; players and cores are
    # opened from the Games app
    case "$type" in hub|app) home_add "$NAME" ;; esac
    say "PROGRESS 100"
    say "DONE"
}

# remove an NZEUS app: its own folder and its Home tile, nothing else (never
# the user's games, BIOS files or saves)
nzapp_remove() {
    grep -Fxq -- "$1" "$INSTALLED" 2>/dev/null || fail "That program was not installed from the App Store."
    nzapp_dir_ok
    lock_apps
    h=$(nzapp_home "$1")
    case "$h" in
        '') ;;                                    # (already gone: just forget it)
        "$GAMES_HOME/$1"|"$CORES_DIR/$1"|"$NZAPP_DIR/$1") rm -rf "$h" || fail "Cannot write to the nzeus folder." ;;
        *) fail "The NZEUS apps folder is wrong." ;;
    esac
    echo "$1" > "$APPDIR/removing.txt"
    forget_installed "$APPDIR/removing.txt"
    home_forget "$APPDIR/removing.txt"
    rm -f "$APPDIR/removing.txt"
    say "DONE"
}

# ---------------------------------------------------------------- commands

case "$1" in
status)
    test -s "$CATALOG" || fail "The list of programs is missing."
    # only names that look right go anywhere near dpkg. One the store installed
    # that this list no longer has is reported as OLD (so it can still be removed)
    if test -s "$INSTALLED"; then
        # tidy up only when no job is running (a job may be installing one right
        # now), and only when dpkg answers properly: a dpkg-query that fails (or a
        # damaged dpkg list after a power cut) must never make programs look removed
        tidy=0
        newsys=0                                  # 1 = a new system image since the last look
        if take_lock; then
            if is_installed dpkg; then
                tidy=1
                : > "$GONE"
                : > "$LOST"
                rm -f "$GONE.unsure"
                is_new_system && newsys=1
            else
                drop_lock
                trap - 0 INT TERM
            fi
        fi
        cat "$INSTALLED" | while read -r n; do
            valid_name "$n" || continue
            h=$(nzapp_home "$n")
            if test -n "$h" || is_nzapp "$n"; then
                # an NZEUS app: its folder, not dpkg, says whether it is there
                if test -n "$h"; then
                    if ! is_nzapp "$n"; then say "OLD $n"; continue; fi
                    say "INSTALLED $n"
                    if nzapp_fields "$n" && test "$(manifest_value "$h/nzeus-app.txt" version)" != "$A_VER"; then
                        say "NEWER $n"            # the owner pinned another version: offer the update
                    fi
                elif test "$tidy" = 1; then
                    went_away "$n"                # its folder is gone
                fi
                continue
            fi
            pkg_status "$n"
            if test "$QRC" = 0 && test "$ST" = "install ok installed"; then
                if in_catalog "$n"; then say "INSTALLED $n"; else say "OLD $n"; fi
            elif test "$tidy" = 1; then
                case "$QRC:$ST" in
                    # not on the system: removed some other way (e.g. apt in the
                    # Terminal), or a new system took it away
                    1:|0:*" not-installed"|0:*" config-files") went_away "$n" ;;
                    0:*) ;;                       # half-installed: kept (Repair finishes it)
                    *) : > "$GONE.unsure" ;;      # no answer from dpkg: tidy nothing this time
                esac
            fi
        done
        if test "$tidy" = 1; then
            if ! test -e "$GONE.unsure"; then
                # what a new system took away is kept for the offer FIRST (a power
                # cut in between then only means the same names are found again)
                if test -s "$LOST"; then
                    lost_add "$LOST"
                    cat "$LOST" >> "$GONE"        # (and it is not installed any more)
                fi
                if test -s "$GONE"; then
                    forget_installed "$GONE"
                    home_forget "$GONE"
                fi
                remember_system                   # (only once all of that is done)
            fi
            rm -f "$GONE" "$GONE.unsure" "$LOST"
            drop_lock
            trap - 0 INT TERM
        fi
    fi
    # what a new system took away, for the store's "Install your programs again?"
    # (skipped: one installed again already, and one the lists no longer have)
    if test -s "$REINSTALL"; then
        while read -r n; do
            valid_name "$n" || continue
            grep -Fxq -- "$n" "$INSTALLED" 2>/dev/null && continue
            in_catalog "$n" || is_nzapp "$n" || continue
            say "LOST $n"
        done < "$REINSTALL"
    fi
    if dpkg_broken; then say "BROKEN"; fi
    ;;
plan)
    test $# = 2 || fail "Usage: nzeus-apps.sh plan NAME"
    check_name "$2"
    lock_apps
    if is_nzapp "$2"; then
        nzapp_plan "$2"
        say "DOWNLOAD $DL"; say "SPACE $SP"; say "EXTRA 0"
        exit 0
    fi
    do_plan "$2"
    need_space $(( DL + SP + SPARE_KB ))
    test "$ALREADY" = 1 || echo "$2 $DL $SP $EX" > "$PLANNED"     # (for the install that follows)
    say "DOWNLOAD $DL"
    say "SPACE $SP"
    say "EXTRA $EX"
    ;;
install)
    test $# = 2 || fail "Usage: nzeus-apps.sh install NAME"
    check_name "$2"
    lock_apps
    if is_nzapp "$2"; then nzapp_install "$2"; exit 0; fi
    do_plan "$2" again
    rm -f "$PLANNED"
    need_space $(( DL + SP + SPARE_KB ))
    QUIET=
    # (also when it is already there: that marks it as installed on purpose)
    run_apt install --no-remove "$2" || fail "$(reason)"
    record_installed "$2"
    home_add "$2"
    # the .deb files are not needed any more ("apt-get clean" would also delete
    # apt's own cache, and making that again takes long on this console)
    find "$ARCHIVES" -maxdepth 1 -type f -name '*.deb' -exec rm -f {} \; 2>/dev/null
    say "DONE"
    ;;
plan-remove)
    test $# = 2 || fail "Usage: nzeus-apps.sh plan-remove NAME"
    check_name_for_remove "$2"
    if is_nzapp "$2" || has_nzapp_dir "$2"; then
        grep -Fxq -- "$2" "$INSTALLED" 2>/dev/null || fail "That program was not installed from the App Store."
        say "EXTRA 0"                             # (an NZEUS app takes nothing else with it)
        exit 0
    fi
    check_remove "$2"
    # the other packages that go with it (e.g. programs that use a library), for the question
    also=$(grep -Fxv -- "$2" "$APPDIR/removing.txt" | tr '\n' ' ')
    rm -f "$APPDIR/removing.txt"
    set -- $also
    say "EXTRA $#"
    test $# = 0 || say "ALSO $*"
    ;;
remove)
    test $# = 2 || fail "Usage: nzeus-apps.sh remove NAME"
    check_name_for_remove "$2"
    if is_nzapp "$2" || has_nzapp_dir "$2"; then nzapp_remove "$2"; exit 0; fi
    check_remove "$2"
    QUIET=1
    run_apt remove "$2" || { QUIET=; fail "$(reason)"; }
    # tidy up what only this program needed, unless that would touch the system
    dry_run autoremove
    sed -n 's/^Remv \([^ ]*\).*/\1/p' "$DRY" > "$APPDIR/autoremoving.txt"
    image_hit "$APPDIR/autoremoving.txt"
    if test $? = 1; then                          # (only a clear "no": else it is skipped)
        run_apt autoremove || true
        cat "$APPDIR/autoremoving.txt" >> "$APPDIR/removing.txt"
    fi
    echo "$2" >> "$APPDIR/removing.txt"
    forget_installed "$APPDIR/removing.txt"
    home_forget "$APPDIR/removing.txt"
    rm -f "$APPDIR/removing.txt" "$APPDIR/autoremoving.txt"
    say "DONE"
    ;;
repair)
    lock_apps
    zram_on
    # finish what dpkg can on its own. It may fail: a package whose dependency
    # never arrived (the card filled up, the power went) cannot be configured
    # here; apt -f install below fetches that dependency, so go on either way
    nice -n 10 dpkg --configure -a >> "$LOG" 2>&1 < /dev/null ||
        echo "(dpkg --configure -a failed: apt -f install comes next)" >> "$LOG"
    # what apt would do to finish: it may undo a half-installed program, but it
    # may never remove a part of the system image
    dry_run -f install || fail "$(reason)"
    sed -n 's/^Remv \([^ ]*\).*/\1/p' "$DRY" > "$APPDIR/removing.txt"
    image_hit "$APPDIR/removing.txt"
    test $? = 1 ||
        fail "Repairing would remove a part of the system, so it was not done. Details are in nzeus/appstore/last.log."
    QUIET=1
    run_apt -f install || { QUIET=; fail "$(reason)"; }
    # still broken after all that: say so, never "DONE"
    if dpkg_broken; then
        dpkg --audit >> "$LOG" 2>&1
        fail "Could not finish the repair. Details are in nzeus/appstore/last.log."
    fi
    forget_installed "$APPDIR/removing.txt"       # (what the repair undid is not installed any more)
    home_forget "$APPDIR/removing.txt"
    rm -f "$APPDIR/removing.txt"
    say "DONE"
    ;;
forget-lost)
    # "Don't ask again": the programs a new system took away are not offered any
    # more (each one can still be installed from the store as usual)
    take_lock || fail "Another install or update is running. Please wait until it is done."
    rm -f "$REINSTALL" || fail "Cannot write to the nzeus folder."
    say "DONE"
    ;;
*)
    echo "usage: nzeus-apps.sh status|plan NAME|install NAME|plan-remove NAME|remove NAME|repair|forget-lost"; exit 2 ;;
esac
