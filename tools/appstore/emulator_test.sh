#!/bin/bash
# emulator_test.sh CATALOG ROOTFS RESULTS [JOBS] - the App Store "does it really run" test.
#
# Runs in WSL Ubuntu (or any Linux PC) as root; it asks sudo for itself.
#   CATALOG   catalog.tsv from build_catalog.py (candidates, before results)
#   ROOTFS    the kept NZEUS Debian build folder made by build-debian.sh
#             (default place: ~/nzeus-rootfs-debian/rootfs). Never changed.
#   RESULTS   emulator-results.json. Packages that already have a result for the
#             same version are skipped, so you can stop the script and start it
#             again later and it continues where it stopped.
#   JOBS      packages tested at the same time (default: number of CPUs / 2)
#
# For every package that still needs a test:
#   1. an overlay mount on top of ROOTFS (the real folder is only READ; everything
#      the test writes goes into a throw-away folder under /var/tmp)
#   2. in that copy, under qemu-mipsel like build-debian.sh: apt-get install with
#      the image's own apt settings and pins
#   3. the start check. Programs: --version, then --help, then -h, 10 seconds each
#      (a program that runs and exits, with any exit code, passes). Python
#      libraries: python3 -c "import MODULE".
#   4. the result is saved to RESULTS at once, the copy is unmounted and deleted
#
# Result words: ok, install-failed, crash, hang, missing-lib.
# A network problem is NOT recorded (the package is tried again next run).
#
# Environment (all optional):
#   NZ_APPTEST_CACHE   apt download cache (default /var/tmp/nzeus-apptest-cache)
#   NZ_APPTEST_LOGS    one log file per package (default: emulator-logs next to RESULTS)
#   NZ_APPTEST_ONLY    a file with package names (one per line): test only those
#   NZ_APPTEST_TIMEOUT seconds per start check (default 10)
#   NZ_APPTEST_STRICT_HANG=1  a program still running at the time limit is a hang even if
#                      it printed output (default: output means it started, e.g. a game)
#   NZ_APPTEST_INSTALL_TIMEOUT seconds for apt-get install (default 1800)
#
# Safety: it never touches an SD card, a console or the real / of this PC.
# Everything it mounts it unmounts again (also when stopped with Ctrl-C).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
QEMU=/usr/bin/qemu-mipsel-static
TAB=$(printf '\t')

die() { echo "emulator_test: ERROR: $*" >&2; exit 1; }
say() { echo "emulator_test: $*"; }

# ------------------------------------------------------------ arguments
test $# -ge 3 || { sed -n '2,38p' "$0"; exit 2; }
CATALOG=$(readlink -f "$1"); ROOTFS=$(readlink -f "$2"); RESULTS=$(readlink -m "$3")
JOBS=${4:-$(( $(nproc) / 2 ))}
test "$JOBS" -ge 1 2>/dev/null || JOBS=1
test -f "$CATALOG" || die "no catalog $CATALOG"
test -x "$ROOTFS/usr/bin/apt-get" || die "$ROOTFS is not a Debian root folder"
case "$ROOTFS" in /mnt/*) die "ROOTFS must be on the Linux disk, not $ROOTFS" ;; esac

# ------------------------------------------------------------ become root
if test "$(id -u)" != 0; then
    exec sudo -E bash "$0" "$CATALOG" "$ROOTFS" "$RESULTS" "$JOBS"
fi
# Run in a private mount namespace: the mounts below must
# never leak into (or be unmounted from) the real system, even with many workers.
if test "${NZ_APPTEST_NS:-0}" != 1; then
    command -v unshare > /dev/null || die "missing tool: unshare"
    exec unshare --mount --propagation private env NZ_APPTEST_NS=1 bash "$0" "$CATALOG" "$ROOTFS" "$RESULTS" "$JOBS"
fi
for t in chroot mount umount flock timeout python3 awk; do
    command -v "$t" > /dev/null || die "missing tool: $t"
done
test -f "$HERE/emulator_enter.py" || die "missing emulator_enter.py"
test -x "$QEMU" || die "missing $QEMU (sudo apt install qemu-user-static binfmt-support)"
test -e /proc/sys/fs/binfmt_misc/qemu-mipsel || die "binfmt for qemu-mipsel is not registered"
grep -q overlay /proc/filesystems || die "this kernel has no overlay file system"

CACHE=$(readlink -m "${NZ_APPTEST_CACHE:-/var/tmp/nzeus-apptest-cache}")
LOGS=${NZ_APPTEST_LOGS:-$(dirname "$RESULTS")/emulator-logs}
START_TIMEOUT=${NZ_APPTEST_TIMEOUT:-10}
INSTALL_TIMEOUT=${NZ_APPTEST_INSTALL_TIMEOUT:-1800}
TOOL=$HERE/emulator_results.py
case "$CACHE" in
    /var/tmp/nzeus-apptest-?*/*|*..*) die "NZ_APPTEST_CACHE must be directly under /var/tmp" ;;
    /var/tmp/nzeus-apptest-?*) ;;
    *) die "NZ_APPTEST_CACHE must be a folder named /var/tmp/nzeus-apptest-SOMETHING" ;;
esac
mkdir -p "$CACHE" "$LOGS" "$(dirname "$RESULTS")"

# Only one run at a time (two runs would fight over the cache and the results).
exec 9> "$CACHE/run.lock"
flock -n 9 || die "another emulator_test.sh is already running"

# ------------------------------------------------------------ safe removal
# Work folders are only ever made by mktemp -d under /var/tmp/nzeus-apptest-*.
is_work_dir() {
    case "$1" in
        /var/tmp/nzeus-apptest-?*) test "$(readlink -f "$1")" != "$CACHE" && test -d "$1" && test "$(dirname "$1")" = /var/tmp ;;
        *) return 1 ;;
    esac
}
# is anything still mounted at or below this folder?
mounted_below() { awk -v r="$1" 'index($2, r "/") == 1 || $2 == r { f = 1 } END { exit !f }' /proc/mounts; }
# stop every process whose root folder is this folder (a postinst can leave one behind)
kill_in_root() {
    local p
    pkill -KILL -f "emulator_enter.py.* $1( |$)" 2> /dev/null
    for p in /proc/[0-9]*; do
        if test "$(readlink "$p/root" 2>/dev/null)" = "$1"; then kill -9 "${p#/proc/}" 2>/dev/null; fi
    done
}
# unmount everything below a work folder (deepest first), then delete it
cleanup_work_dir() {
    local d=$1 m
    is_work_dir "$d" || return 0
    kill_in_root "$d/merged"
    sleep 0.2
    for m in $(awk -v r="$d" 'index($2, r "/") == 1 { print $2 }' /proc/mounts | sort -r); do
        umount "$m" 2>/dev/null || umount -l "$m" 2>/dev/null || true
    done
    if mounted_below "$d"; then
        echo "emulator_test: WARNING: $d is still mounted, not deleting it" >&2
        return 1
    fi
    rm -rf --one-file-system "$d"
}

# Leftovers of an earlier run that was killed hard: clean them up first.
for d in /var/tmp/nzeus-apptest-*; do
    test "$(readlink -f "$d")" = "$CACHE" && continue
    if is_work_dir "$d"; then say "cleaning leftover $d"; cleanup_work_dir "$d" || true; fi
done

# ------------------------------------------------------------ one test copy
# new_copy WORKER: make the work folder, mount the overlay, proc, sys, dev and the
# worker's apt cache. Sets WD (work folder) and M (the root folder to chroot into).
WD=
M=
new_copy() {
    local w=$1
    WD=$(mktemp -d /var/tmp/nzeus-apptest-XXXXXX) || return 1
    is_work_dir "$WD" || { echo "emulator_test: unexpected work folder $WD" >&2; WD=; return 1; }
    mkdir "$WD/upper" "$WD/work" "$WD/merged"
    M=$WD/merged
    mount -t overlay overlay -o "lowerdir=$ROOTFS,upperdir=$WD/upper,workdir=$WD/work" "$M" || return 1
    # Every command runs through emulator_enter.py in its own new mount + PID world: it
    # mounts its own (partly covered) /proc, pivots into the copy and detaches the PC's
    # root (no /mnt/c, no real /dev), and drops mount/mknod/chroot/rawio/module/boot powers.
    # NSCH_NET keeps the PC's network (only the apt download uses it); NSCH has its own
    # empty network world with just the loopback: package scripts cannot reach any network.
    NSCH_NET=(unshare --mount --pid --ipc --uts --fork --kill-child python3 "$HERE/emulator_enter.py" "$M")
    NSCH=(unshare --mount --pid --ipc --uts --net --fork --kill-child python3 "$HERE/emulator_enter.py" --lo "$M")
    # No /sys at all (the empty folder stays), and a small private /dev with only the
    # six harmless device nodes plus its own devpts: a package script running as root
    # can then never reach the real devices or disks of this PC.
    mount -t tmpfs -o mode=755,size=4m,nosuid,noexec tmpfs "$M/dev" || return 1
    mknod -m 666 "$M/dev/null" c 1 3 && mknod -m 666 "$M/dev/zero" c 1 5         && mknod -m 666 "$M/dev/full" c 1 7 && mknod -m 666 "$M/dev/random" c 1 8         && mknod -m 666 "$M/dev/urandom" c 1 9 && mknod -m 666 "$M/dev/tty" c 5 0 || return 1
    mkdir "$M/dev/pts"
    mount -t devpts -o newinstance,ptmxmode=0666,mode=0620 devpts "$M/dev/pts" || return 1
    ln -s pts/ptmx "$M/dev/ptmx"
    ln -s /proc/self/fd "$M/dev/fd"
    mkdir -p "$CACHE/worker-$w/archives/partial" "$CACHE/worker-$w/lists"
    mount --bind "$CACHE/worker-$w/archives" "$M/var/cache/apt/archives" || return 1
    mount --bind "$CACHE/worker-$w/lists" "$M/var/lib/apt/lists" || return 1
    # qemu: only needed inside when the binfmt entry has no F (fixed) flag
    if ! grep -q '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-mipsel; then
        install -D -m 755 "$QEMU" "$M$QEMU"
        local interp
        interp=$(sed -n 's/^interpreter //p' /proc/sys/fs/binfmt_misc/qemu-mipsel)
        if test -n "$interp" && test "$interp" != "$QEMU"; then install -D -m 755 "$interp" "$M$interp"; fi
    fi
    rm -f "$M/etc/resolv.conf"; cp /etc/resolv.conf "$M/etc/resolv.conf"
    # like build-debian.sh: no services are started inside the copy
    printf '#!/bin/sh\nexit 101\n' > "$M/usr/sbin/policy-rc.d"; chmod 755 "$M/usr/sbin/policy-rc.d"
}

# The sandbox itself could not be built (emulator_enter.py exit 213): stop the WHOLE run.
# This must never be mistaken for a package that failed to install.
fatal_setup() {
    echo "the sandbox could not be set up (see $1)" > "$CACHE/setup-failed"
    kill -TERM $$   # $$ is the main script even inside a worker
}
in_copy() {
    "${NSCH[@]}" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin:/usr/games HOME=/root LANG=C.UTF-8 \
        TERM=xterm DEBIAN_FRONTEND=noninteractive DEBCONF_NONINTERACTIVE_SEEN=true "$@" < /dev/null
    local r=$?
    if test $r -eq 213; then fatal_setup in_copy; fi
    return $r
}
APT_OPTS=(-y -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold
          -o Dpkg::Options::=--force-unsafe-io -o Acquire::Retries=3)

# ------------------------------------------------------------ one package
# test_package WORKER NAME KIND COMMAND VERSION
# Prints the result word on the last line of stdout ("ok", ..., or "retry").
CHILD=
# run_waiting OUTFILE COMMAND...: run in the background and wait (a stop signal then acts
# at once). Output goes through a pipe into OUTFILE, so the package code never holds a
# file of the PC's disk as its standard output.
run_waiting() {
    local out=$1; shift
    ( "$@" < /dev/null 2>&1 | cat > "$out"; exit "${PIPESTATUS[0]}" ) & CHILD=$!
    wait "$CHILD"; local rc=$?
    CHILD=
    if test $rc -eq 213; then fatal_setup "$out"; fi
    return $rc
}
NETWORK_ERRORS='Could not resolve|Temporary failure|Failed to fetch|Connection (timed out|failed|refused)|Unable to connect|Hash Sum mismatch|Bad header|Err:[0-9]+ http|Undetermined Error|Reading from server'

test_package() {
    local w=$1 name=$2 kind=$3 cmd=$4 ver=$5
    local log=$LOGS/$name.log out rc flag verdict seen_lib seen_crash seen_hang
    : > "$log"
    echo "package $name $ver ($kind, command $cmd)" >> "$log"
    new_copy "$w" >> "$log" 2>&1 || { echo "could not set up the test copy" >> "$log"; RESULT=retry; return; }
    # a worker starts with a copy of the package lists made once in main
    # 1. download only (no package code runs; this is the only step with the network)
    run_waiting "$WD/dl.out" timeout -k 30 "$INSTALL_TIMEOUT" "${NSCH_NET[@]}" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root \
        LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive DEBCONF_NONINTERACTIVE_SEEN=true \
        apt-get "${APT_OPTS[@]}" install --download-only "$name"
    rc=$?
    if test $rc -ne 0; then
        tail -n 30 "$WD/dl.out" >> "$log"
        if grep -Eq "$NETWORK_ERRORS" "$WD/dl.out"; then echo "network problem: not recorded" >> "$log"; RESULT=retry; return; fi
        echo "apt-get download failed (exit $rc)" >> "$log"
        RESULT=install-failed; return
    fi
    # 2. the real install, offline: the package scripts run in a network world of their own
    run_waiting "$WD/apt.out" timeout -k 30 "$INSTALL_TIMEOUT" "${NSCH[@]}" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root \
        LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive DEBCONF_NONINTERACTIVE_SEEN=true \
        apt-get "${APT_OPTS[@]}" install "$name"
    rc=$?
    tail -n 60 "$WD/apt.out" >> "$log"
    if test $rc -ne 0; then
        echo "apt-get install failed (exit $rc); a package script that needs the network fails here on purpose" >> "$log"
        RESULT=install-failed; return
    fi
    for bad in systemd systemd-sysv udev dbus; do
        if in_copy dpkg-query -W -f='${Status}' "$bad" 2>/dev/null | grep -q 'install ok installed'; then
            echo "$bad got installed (the Deck blocks it)" >> "$log"; RESULT=install-failed; return
        fi
    done

    if test "$kind" = lib; then
        # a Python library: it must import
        run_waiting "$WD/run.out" timeout -k 2 $((START_TIMEOUT * 6)) "${NSCH[@]}" /usr/bin/env -i PATH=/usr/bin:/bin HOME=/root LANG=C.UTF-8 \
            python3 -c "import $cmd"
        rc=$?
        tail -n 20 "$WD/run.out" >> "$log"
        echo "import $cmd: exit $rc" >> "$log"
        if test $rc -eq 0; then RESULT=ok
        elif test $rc -eq 124 || test $rc -eq 137; then RESULT=hang
        elif grep -Eq 'cannot open shared object|ModuleNotFoundError|ImportError' "$WD/run.out"; then RESULT=missing-lib
        else RESULT=crash; fi
        return
    fi

    # a program: it has to exist, then one of three flags must run and exit
    if ! in_copy sh -c "command -v $cmd" > /dev/null 2>&1; then
        echo "command $cmd not found after the install" >> "$log"; RESULT=install-failed; return
    fi
    seen_lib=0; seen_crash=0; seen_hang=0; verdict=
    for flag in --version --help -h; do
        run_waiting "$WD/run.out" timeout -k 2 "$START_TIMEOUT" "${NSCH[@]}" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin:/usr/games \
            HOME=/root LANG=C.UTF-8 TERM=xterm "$cmd" "$flag"
        rc=$?
        { echo "--- $cmd $flag: exit $rc"; head -c 600 "$WD/run.out" | tr -cd '[:print:][:space:]'; echo; } >> "$log"
        if grep -Eq 'error while loading shared libraries|cannot open shared object' "$WD/run.out"; then
            seen_lib=1
        elif test $rc -eq 124 || test $rc -eq 137; then
            # Still running at the time limit. A full-screen game that drew its
            # screen and waits for a key has started fine; a program that printed
            # nothing at all is stuck. (NZ_APPTEST_STRICT_HANG=1: any wait is a hang.)
            if test -s "$WD/run.out" && test "${NZ_APPTEST_STRICT_HANG:-0}" != 1; then
                echo "(ran until the time limit and printed output: counts as started)" >> "$log"
                verdict=ok; break
            fi
            seen_hang=1
        elif test $rc -ge 129 && test $rc -le 159 && test $rc -ne 130 && test $rc -ne 143; then
            seen_crash=1   # killed by a signal (segfault, illegal instruction, abort ...)
        elif test $rc -eq 126 || test $rc -eq 127; then
            seen_crash=1
        else
            verdict=ok; break
        fi
    done
    if test -n "$verdict"; then RESULT=ok
    elif test $seen_lib = 1; then RESULT=missing-lib
    elif test $seen_crash = 1; then RESULT=crash
    else RESULT=hang; fi
}

# ------------------------------------------------------------ isolation self-check
# NZ_APPTEST_PROBE=1: make one test copy, show what a package script could see in it, exit.
if test "${NZ_APPTEST_PROBE:-0}" = 1; then
    new_copy 1 || die "cannot make a test copy"
    SELF=(unshare --mount --pid --ipc --uts --net --fork --kill-child python3 "$HERE/emulator_enter.py" --lo --selftest "$M")
    echo "== what is visible"
    echo "ls /:";         in_copy ls -A / | tr -s '[:space:]' ' '; echo
    echo "ls /mnt:";      in_copy ls -A /mnt
    echo "ls /dev:";      in_copy ls -A /dev | tr -s '[:space:]' ' '; echo
    echo "ls /sys:";      in_copy ls -A /sys
    echo "ls /proc (process numbers):"; in_copy sh -c 'ls /proc | grep -E "^[0-9]+$" | tr -s "[:space:]" " "'; echo
    echo "/proc/1/root/mnt/c exists?"; in_copy sh -c 'test -e /proc/1/root/mnt/c && echo YES-LEAK || echo no'
    echo "block devices visible:"; in_copy sh -c 'ls /dev/sd* /dev/nvme* 2>&1 | head -2'
    echo "capabilities of a package script (CapInh CapPrm CapEff CapBnd CapAmb):"
    in_copy sh -c 'grep "^Cap" /proc/self/status'
    echo "open files of a package script (the listing itself shows one more):"
    in_copy sh -c 'ls /proc/self/fd | tr -s "[:space:]" " "'; echo
    echo "network of a package script (only lo; the route table has only its header line):"
    in_copy sh -c 'tail -n +3 /proc/net/dev | cut -d: -f1; wc -l < /proc/net/route'
    echo "== escape attempts (each must fail)"
    echo "1. chroot break (needs CAP_SYS_CHROOT):"
    in_copy sh -c 'mkdir /tmp/x && chroot /tmp/x /bin/true; echo "exit $?"; ls -A / | tr -s "[:space:]" " "; echo'
    echo "2. mknod a block device + mount it:"
    in_copy sh -c 'mknod /dev/x b 8 16; echo "mknod exit $?"; mkdir -p /tmp/m; mount /dev/x /tmp/m; echo "mount exit $?"; ls -A / | tr -s "[:space:]" " "; echo'
    echo "3. mount -t sysfs:"
    in_copy sh -c 'mount -t sysfs sysfs /sys; echo "exit $?"; ls -A /sys | wc -l'
    echo "4. /proc/sysrq-trigger (device must be /dev/null = 1:3; the write is only done then):"
    in_copy sh -c 'd=$(stat -c %t:%T /proc/sysrq-trigger); echo "device $d"; if test "$d" = 1:3; then echo b > /proc/sysrq-trigger && echo "write went to /dev/null, nothing happened"; else echo "NOT covered - write skipped"; fi'
    echo "5. write /proc/sys (read-only?):"
    in_copy sh -c 'echo 1 > /proc/sys/kernel/panic; echo "exit $?"'
    echo "6. the controlling terminal (TIOCSTI): /dev/tty must not open:"
    in_copy sh -c 'cat /dev/tty; echo "exit $?"'
    echo "7. run a Windows program through WSL interop:"
    in_copy python3 -c "
import os
open('/tmp/x.exe', 'wb').write(b'MZ' + bytes(200))
os.chmod('/tmp/x.exe', 0o755)"
    in_copy sh -c '/tmp/x.exe; echo "x.exe exit $?"; /mnt/c/Windows/System32/cmd.exe /c ver; echo "cmd.exe exit $?"; ls /init /run/WSL 2>&1 | head -3'
    echo "8. the same attacks natively (x86-64 helper inside the finished sandbox; the"
    echo "   'control' line shows the inode-number attack WORKS before the powers are dropped):"
    "${SELF[@]}" < /dev/null 2>&1 | cat
    cleanup_work_dir "$WD"
    exit 0
fi

# ------------------------------------------------------------ the package lists (once)
# apt-get update once, in a throw-away copy; every worker starts from these lists.
MASTER=$CACHE/lists-master
prepare_lists() {
    say "apt-get update (once) ..."
    new_copy 0 || die "cannot make the first test copy"
    local wd=$WD
    # shares the lists folder of worker 0; workers copy it into their own
    # preflight: both kinds of sandbox must start (a broken sandbox stops the run here)
    "${NSCH[@]}" /bin/true < /dev/null || die "the offline sandbox does not start (unshare/python3/pivot_root problem)"
    "${NSCH_NET[@]}" /bin/true < /dev/null || die "the sandbox does not start"
    if ! timeout 600 "${NSCH_NET[@]}" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root LANG=C.UTF-8 \
            DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 update > "$LOGS/_apt-update.log" 2>&1; then
        tail -n 20 "$LOGS/_apt-update.log"
        cleanup_work_dir "$wd"
        die "apt-get update failed (network?)"
    fi
    cleanup_work_dir "$wd"
    rm -rf "$MASTER"; mkdir -p "$MASTER"
    cp -a "$CACHE/worker-0/lists/." "$MASTER/"
}

# ------------------------------------------------------------ the queue and workers
QUEUE=$CACHE/queue.txt
python3 "$TOOL" todo "$CATALOG" "$RESULTS" > "$QUEUE" || die "cannot read the catalog or results"
if test -n "${NZ_APPTEST_ONLY:-}"; then
    # keep only the names listed in that file
    awk -F"$TAB" 'NR == FNR { want[$1] = 1; next } ($1 in want)' "$NZ_APPTEST_ONLY" "$QUEUE" > "$QUEUE.only"
    mv "$QUEUE.only" "$QUEUE"
fi
TOTAL=$(wc -l < "$QUEUE")
say "$TOTAL packages to test, $JOBS at a time (results: $RESULTS)"
test "$TOTAL" -gt 0 || { say "nothing to do"; exit 0; }

prepare_lists

next_line() {  # take the first line from the queue (locked, so workers never take the same one)
    (
        flock 8
        line=$(head -n 1 "$QUEUE")
        if test -n "$line"; then sed -i 1d "$QUEUE"; fi
        printf '%s' "$line"
    ) 8> "$QUEUE.lock"
}

worker() {
    local w=$1 line name kind cmd ver t0 t1 secs
    WD=
    trap 'cleanup_work_dir "$WD"' EXIT
    # a stop signal: ignore further ones (Ctrl-C reaches every process) while cleaning up
    trap 'trap "" INT TERM; exit 143' INT TERM
    # this worker's own copy of the package lists (apt only takes a lock in there)
    rm -rf "$CACHE/worker-$w/lists"
    mkdir -p "$CACHE/worker-$w/lists"
    cp -a "$MASTER/." "$CACHE/worker-$w/lists/"
    while :; do
        line=$(next_line)
        test -n "$line" || break
        IFS="$TAB" read -r name kind cmd ver <<< "$line"
        RESULT=
        t0=$(date +%s.%N)
        test_package "$w" "$name" "$kind" "$cmd" "$ver"
        t1=$(date +%s.%N)
        cleanup_work_dir "$WD" || true
        WD=
        secs=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.1f", b - a }')
        case "$RESULT" in
            ok|install-failed|crash|hang|missing-lib)
                python3 "$TOOL" record "$RESULTS" "$name" "$ver" "$RESULT" "$secs"
                echo "[w$w] $name $ver: $RESULT (${secs}s)" ;;
            *)  echo "[w$w] $name $ver: not recorded (${RESULT:-no answer}), will be retried next run" ;;
        esac
    done
}

echo "$$" > "$CACHE/run.pid"
rm -f "$CACHE/setup-failed"
trap 'trap "" INT TERM; say "stopping, cleaning up ..."; kill $(jobs -p) 2>/dev/null; wait; if test -e "$CACHE/setup-failed"; then echo "emulator_test: STOPPED: $(cat "$CACHE/setup-failed")" >&2; exit 3; fi; exit 130' INT TERM
for ((i = 1; i <= JOBS; i++)); do
    worker "$i" &
done
wait
say "finished. Results so far:"
python3 "$TOOL" summary "$RESULTS"
