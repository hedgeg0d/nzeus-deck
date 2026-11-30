#!/bin/bash
# emulator_test.sh CATALOG ROOTFS RESULTS [JOBS] - the App Store "does it really run" test.
#
# Runs in WSL Ubuntu (or any Linux PC with systemd) as root; it asks sudo for itself.
#   CATALOG   catalog.tsv from build_catalog.py (candidates, before results)
#   ROOTFS    the kept NZEUS Debian build folder made by build-debian.sh
#             (default place: ~/nzeus-rootfs-debian/rootfs). Never changed.
#             Its processor type picks the emulator: mipsel (the HiChip port,
#             qemu-mipsel) or arm64 (the RK3326 port, qemu-aarch64).
#   RESULTS   emulator-results.json. Packages that already have a result for the
#             same version are skipped, so you can stop the script and start it
#             again later and it continues where it stopped.
#   JOBS      packages tested at the same time (default: number of CPUs / 2)
#
# For every package that still needs a test:
#   1. a throw-away copy of ROOTFS: an overlay mount whose writable layer is a 3 GB
#      memory disk (the real folder is only READ)
#   2. the download (image's own apt, PC network, no package code yet), then the
#      install under qemu (mipsel or aarch64) with the image's own apt settings and pins, offline
#   3. the start check. Programs: --version, then --help, then -h, 10 seconds each
#      (a program that runs and exits, with any exit code, passes). Python
#      libraries: python3 -c "import MODULE".
#   4. the result is saved to RESULTS at once, the copy is unmounted and deleted
# Every step runs in its own sandbox (emulator_enter.py): no PC folders, no real
# devices, few Linux powers, a system call filter, memory and process limits.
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
#   NZ_APPTEST_PROBE=1 do not test: try the sandbox escapes once and show the answers
#
# Safety: it never touches an SD card, a console or the real / of this PC.
# Everything it mounts it unmounts again (also when stopped with Ctrl-C).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
TAB=$(printf '\t')

# Limits (see the report for why these numbers):
UPPER_SIZE=3g          # writable layer of one test copy (memory disk)
BOX_MEMORY=4294967296  # memory of one worker's sandboxes (4 GiB, includes its memory disk)
BOX_PIDS=1024          # processes + threads of one worker's sandboxes
ALL_PIDS=8192          # processes + threads of all sandboxes together
ALL_MEMORY_PERCENT=60  # all sandboxes together: at most this share of the PC's memory
OUTPUT_LIMIT=20M       # output kept from one command
BOX_KILL_AFTER=2       # seconds between the polite stop and the KILL at a time limit

die() { echo "emulator_test: ERROR: $*" >&2; exit 1; }
say() { echo "emulator_test: $*"; }

# ------------------------------------------------------------ arguments
test $# -ge 3 || { sed -n '2,41p' "$0"; exit 2; }
CATALOG=$(readlink -f "$1"); ROOTFS=$(readlink -f "$2"); RESULTS=$(readlink -m "$3")
JOBS=${4:-$(( $(nproc) / 2 ))}
test "$JOBS" -ge 1 2>/dev/null || JOBS=1
test -f "$CATALOG" || die "no catalog $CATALOG"
test -x "$ROOTFS/usr/bin/apt-get" || die "$ROOTFS is not a Debian root folder"
# The root folder's processor type, from its apt-get program's ELF header (bytes 5, 6
# and 19-20: 32/64 bit, little-endian, the processor), picks the emulator
case "$(od -An -tx1 -N20 "$ROOTFS/usr/bin/apt-get" | tr -d ' 
')" in
    7f454c460101*0800) QEMU_NAME=qemu-mipsel ;;      # MIPS, 32-bit little-endian (mipsel)
    7f454c460201*b700) QEMU_NAME=qemu-aarch64 ;;     # AArch64 (arm64)
    *) die "$ROOTFS is neither a mipsel nor an arm64 root folder" ;;
esac
QEMU=/usr/bin/$QEMU_NAME-static
BINFMT=/proc/sys/fs/binfmt_misc/$QEMU_NAME
case "$ROOTFS" in /mnt/*) die "ROOTFS must be on the Linux disk, not $ROOTFS" ;; esac

# ------------------------------------------------------------ become root
if test "$(id -u)" != 0; then
    exec sudo -E bash "$0" "$CATALOG" "$ROOTFS" "$RESULTS" "$JOBS"
fi
# A systemd "scope" of our own, so we may make cgroups (memory and process limits)
# below it. It disappears again when this script ends.
if test "${NZ_APPTEST_SCOPE:-0}" != 1; then
    command -v systemd-run > /dev/null && test -d /run/systemd/system ||
        die "needs systemd (systemd-run): the sandboxes' memory and process limits use it"
    exec systemd-run --scope --quiet --collect -p Delegate=yes \
        env NZ_APPTEST_SCOPE=1 bash "$0" "$CATALOG" "$ROOTFS" "$RESULTS" "$JOBS"
fi
# Run in a private mount namespace: the mounts below must
# never leak into (or be unmounted from) the real system, even with many workers.
if test "${NZ_APPTEST_NS:-0}" != 1; then
    command -v unshare > /dev/null || die "missing tool: unshare"
    exec unshare --mount --propagation private env NZ_APPTEST_NS=1 bash "$0" "$CATALOG" "$ROOTFS" "$RESULTS" "$JOBS"
fi
for t in mount umount flock timeout python3 awk head tac; do
    command -v "$t" > /dev/null || die "missing tool: $t"
done
test -f "$HERE/emulator_enter.py" || die "missing emulator_enter.py"
test -x "$QEMU" || die "missing $QEMU (sudo apt install qemu-user-static binfmt-support)"
test -e "$BINFMT" || die "binfmt for $QEMU_NAME is not registered"
grep -q overlay /proc/filesystems || die "this kernel has no overlay file system"
test "$(uname -m)" = x86_64 || die "the sandbox is written for x86-64 Linux only"

CACHE=$(readlink -m "${NZ_APPTEST_CACHE:-/var/tmp/nzeus-apptest-cache}")
LOGS=${NZ_APPTEST_LOGS:-$(dirname "$RESULTS")/emulator-logs}
START_TIMEOUT=${NZ_APPTEST_TIMEOUT:-10}
INSTALL_TIMEOUT=${NZ_APPTEST_INSTALL_TIMEOUT:-1800}
TOOL=$HERE/emulator_results.py
ENTER=$HERE/emulator_enter.py
case "$CACHE" in
    /var/tmp/nzeus-apptest-?*/*|*..*) die "NZ_APPTEST_CACHE must be directly under /var/tmp" ;;
    /var/tmp/nzeus-apptest-?*) ;;
    *) die "NZ_APPTEST_CACHE must be a folder named /var/tmp/nzeus-apptest-SOMETHING" ;;
esac
mkdir -p "$CACHE" "$LOGS" "$(dirname "$RESULTS")"
chmod 700 "$CACHE"   # only root may even look inside the cache
LISTS=$CACHE/lists-master   # the package lists: written only by "apt-get update"

# Only one run at a time (two runs would fight over the cache and the results).
exec 9> "$CACHE/run.lock"
flock -n 9 || die "another emulator_test.sh is already running"
# ... and only one on this PC at all, also with another cache (each processor type
# has its own): a run cleans up the work folders a killed run left behind, which
# would be the other run's live ones. (This name is not one of /var/tmp/nzeus-apptest-*.)
exec 8> /var/tmp/nzeus-apptest.lock
flock -n 8 || die "another emulator_test.sh is already running (another cache)"

# ------------------------------------------------------------ cgroups (limits)
# The scope's cgroup gets two parts: "main" (this script and its helpers) and
# "boxes" (every sandbox), and "boxes" one part per worker (w0, w1, ...).
CG=/sys/fs/cgroup$(sed -n 's/^0:://p' /proc/self/cgroup)
case "$CG" in /sys/fs/cgroup/*.scope) ;; *) die "not in a systemd scope (cgroup $CG)" ;; esac
mkdir -p "$CG/main" "$CG/boxes" || die "cannot make cgroups in $CG"
for p in $(cat "$CG/cgroup.procs"); do echo "$p" > "$CG/main/cgroup.procs" 2>/dev/null; done
echo "+memory +pids" > "$CG/cgroup.subtree_control" || die "cannot switch on memory/pids limits in $CG"
echo "+memory +pids" > "$CG/boxes/cgroup.subtree_control" || die "cannot switch on memory/pids limits"
MEM_TOTAL=$(( $(awk '/^MemTotal:/ { print $2 }' /proc/meminfo) * 1024 ))   # bytes
echo $(( MEM_TOTAL / 100 * ALL_MEMORY_PERCENT )) > "$CG/boxes/memory.max" || die "cannot set memory.max"
echo "$ALL_PIDS" > "$CG/boxes/pids.max" || die "cannot set pids.max"
CGW=
# make_cgroup N: the cgroup of worker N (sets CGW)
# (and "wNc" for the clean-copy check, see clean_copy_works)
make_cgroup() {
    local c
    CGW=$CG/boxes/w$1
    for c in "$CGW" "${CGW}c"; do
        mkdir -p "$c" && echo "$BOX_MEMORY" > "$c/memory.max" && echo "$BOX_PIDS" > "$c/pids.max" || return 1
    done
}

# ------------------------------------------------------------ safe removal
# Work folders are only ever made by mktemp -d under /var/tmp/nzeus-apptest-*.
# A download cache has the same kind of name (NZ_APPTEST_CACHE, e.g. one per
# processor type) and a run.lock inside: never a work folder, never deleted here.
is_work_dir() {
    case "$1" in
        /var/tmp/nzeus-apptest-?*) test "$(readlink -f "$1")" != "$CACHE" && test -d "$1" &&
                                   test "$(dirname "$1")" = /var/tmp && ! test -e "$1/run.lock" ;;
        *) return 1 ;;
    esac
}
# is anything still mounted at or below this folder?
mounted_below() { awk -v r="$1" 'index($2, r "/") == 1 || $2 == r { f = 1 } END { exit !f }' /proc/mounts; }
# stop every process of this worker's sandboxes (cgroup.kill), and, as a second net,
# every process whose root folder is this folder
kill_in_root() {
    local p
    if test -n "$CGW" && test -e "$CGW/cgroup.kill"; then echo 1 > "$CGW/cgroup.kill" 2>/dev/null; fi
    pkill -KILL -f "emulator_enter.py.* $1( |$)" 2> /dev/null
    for p in /proc/[0-9]*; do
        if test "$(readlink "$p/root" 2>/dev/null)" = "$1"; then kill -9 "${p#/proc/}" 2>/dev/null; fi
    done
}
# unmount everything below a work folder (newest mount first), then delete it
cleanup_work_dir() {
    local d=$1 m
    is_work_dir "$d" || return 0
    kill_in_root "$d/merged"
    sleep 0.2
    for m in $(awk -v r="$d" 'index($2, r "/") == 1 { print $2 }' /proc/mounts | tac); do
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
# The cache: old per-worker list copies are not used any more; then remove anything
# unsafe (set-user-ID files, file capabilities, links, device files).
rm -rf "$CACHE"/worker-[0-9]*/lists
python3 -I "$ENTER" --scrub "$CACHE" > /dev/null || die "cannot check the cache $CACHE"

# ------------------------------------------------------------ stopping
WD=
CHILD=
rm -f "$CACHE/setup-failed"
on_stop() {
    trap "" INT TERM
    say "stopping, cleaning up ..."
    kill $(jobs -p) 2>/dev/null
    wait
    cleanup_work_dir "$WD"
    rmdir "$CG"/boxes/w* 2>/dev/null
    if test -e "$CACHE/setup-failed"; then echo "emulator_test: STOPPED: $(cat "$CACHE/setup-failed")" >&2; exit 3; fi
    exit 130
}
trap on_stop INT TERM
# The sandbox itself could not be set up: stop the WHOLE run.
# This must never be mistaken for a package that failed to install.
fatal_setup() {
    echo "the sandbox could not be set up (see $1)" > "$CACHE/setup-failed"
    tail -n 5 "$1" >> "$CACHE/setup-failed" 2>/dev/null
    kill -TERM $$   # $$ is the main script, even inside a worker
}

# ------------------------------------------------------------ one test copy
# new_copy: make the work folder, the memory disk, the overlay and a tiny /dev.
# Sets WD (work folder) and M (the copy's root folder).
M=
new_copy() {
    WD=$(mktemp -d /var/tmp/nzeus-apptest-XXXXXX) || return 1
    is_work_dir "$WD" || { echo "emulator_test: unexpected work folder $WD" >&2; WD=; return 1; }
    mkdir "$WD/rw" "$WD/merged"
    M=$WD/merged
    # the copy's writable layer is a memory disk with a size limit: a package can never
    # fill the PC's disk, and everything it wrote is gone when the disk is unmounted
    mount -t tmpfs -o "size=$UPPER_SIZE,nr_inodes=1m,mode=700" tmpfs "$WD/rw" || return 1
    mkdir "$WD/rw/upper" "$WD/rw/work"
    mount -t overlay overlay -o "lowerdir=$ROOTFS,upperdir=$WD/rw/upper,workdir=$WD/rw/work" "$M" || return 1
    # No /sys at all (the empty folder stays), and a small private /dev with only the
    # six harmless device nodes plus its own devpts: a package script running as root
    # can then never reach the real devices or disks of this PC.
    mount -t tmpfs -o mode=755,size=4m,nosuid,noexec tmpfs "$M/dev" || return 1
    mknod -m 666 "$M/dev/null" c 1 3 && mknod -m 666 "$M/dev/zero" c 1 5 && mknod -m 666 "$M/dev/full" c 1 7 &&
        mknod -m 666 "$M/dev/random" c 1 8 && mknod -m 666 "$M/dev/urandom" c 1 9 && mknod -m 666 "$M/dev/tty" c 5 0 || return 1
    mkdir "$M/dev/pts"
    mount -t devpts -o newinstance,ptmxmode=0666,mode=0620 devpts "$M/dev/pts" || return 1
    ln -s pts/ptmx "$M/dev/ptmx"
    ln -s /proc/self/fd "$M/dev/fd"
    # qemu: only needed inside when the binfmt entry has no F (fixed) flag
    if ! grep -q '^flags:.*F' "$BINFMT"; then
        install -D -m 755 "$QEMU" "$M$QEMU"
        local interp
        interp=$(sed -n 's/^interpreter //p' "$BINFMT")
        if test -n "$interp" && test "$interp" != "$QEMU"; then install -D -m 755 "$interp" "$M$interp"; fi
    fi
    rm -f "$M/etc/resolv.conf"; cp /etc/resolv.conf "$M/etc/resolv.conf"
    # like build-debian.sh: no services are started inside the copy
    printf '#!/bin/sh\nexit 101\n' > "$M/usr/sbin/policy-rc.d"; chmod 755 "$M/usr/sbin/policy-rc.d"
    mkdir -p "$M/var/cache/apt/archives/partial"
}

# copy_intact: the parts of the copy the sandbox setup relies on are still plain
# (a package script running as root could replace them)
copy_intact() {
    test -d "$M/proc" && ! test -L "$M/proc" && test -c "$M/dev/null" && ! test -L "$M/dev/null"
}
oom_kills() { awk '$1 == "oom_kill" { print $2 }' "$CGW/memory.events" 2>/dev/null; }
# clean_copy_works NET|OFF [emulator_enter OPTION...]: does the same sandbox, with the
# same options (folders shown inside, network), start in a brand new, untouched copy?
clean_copy_works() {
    local wd=$WD m=$M ok=0 net=$1; shift
    local uns=(unshare --mount --pid --ipc --uts --fork --kill-child) opts=()
    if test "$net" = off; then uns+=(--net); opts+=(--lo); fi
    if new_copy > /dev/null 2>&1; then
        timeout -k 2 60 "${uns[@]}" python3 -I "$ENTER" --status-fd 3 --cgroup "${CGW}c" "${opts[@]}" \
            "$@" "$M" /bin/true 3> "$WD/status" < /dev/null > /dev/null 2>&1
        test "$(cat "$WD/status" 2>/dev/null)" = ok && ok=1
    fi
    cleanup_work_dir "$WD"
    WD=$wd; M=$m
    test $ok = 1
}

# box NET|OFF OUTFILE SECONDS [emulator_enter OPTION...] ROOT COMMAND [ARG...]
# Runs one command in the test copy, in a sandbox of its own, in the background (a stop
# signal then acts at once), with a time limit. OFF = own empty network world.
# Output (at most OUTPUT_LIMIT) goes through a pipe into OUTFILE, so the package code
# never holds a file of the PC's disk. The sandbox writes "ok" into WD/status (file 3)
# as its very last step before the command. (The exit code is not trusted for that: a
# package could exit with any number.) When the status is not "ok":
#   - the package damaged the copy, or the same sandbox (same options) starts fine in a
#     brand new copy (then the reason is the time limit, the memory limit, or damage):
#     this PACKAGE broke it. The reason goes to WD/box-failed (the package is recorded
#     install-failed) and the run goes on.
#   - otherwise the sandbox itself is broken: the WHOLE run stops (fatal_setup).
box() {
    local net=$1 out=$2 secs=$3 rc oom0 reason= a pre=(); shift 3
    local uns=(unshare --mount --pid --ipc --uts --fork --kill-child)
    local opts=(--status-fd 3 --cgroup "$CGW")
    if test "$net" = off; then uns+=(--net); opts+=(--lo); fi
    rm -f "$WD/box-failed"
    if ! copy_intact; then
        echo "the package damaged the test copy (/proc or /dev/null is not what it was)" | tee "$WD/box-failed" > "$out"
        return 213
    fi
    : > "$WD/status"
    oom0=$(oom_kills)
    # (unshare ignores the polite TERM signal, so the KILL 2 s later is what ends a hang)
    ( timeout -k "$BOX_KILL_AFTER" "$secs" "${uns[@]}" python3 -I "$ENTER" "${opts[@]}" "$@" 3> "$WD/status" < /dev/null 2>&1 |
        head -c "$OUTPUT_LIMIT" > "$out"; exit "${PIPESTATUS[0]}" ) & CHILD=$!
    wait "$CHILD"; rc=$?
    CHILD=
    test "$(cat "$WD/status" 2>/dev/null)" = ok && return $rc
    if ! copy_intact; then
        reason="the package damaged the test copy"
    else
        # same options in a brand new copy (tried twice, in case the PC was just busy):
        # if it starts there, the sandbox is fine and only this package's copy is not
        for a in "$@"; do test "$a" = "$M" && break; pre+=("$a"); done  # this box's options
        if clean_copy_works "$net" "${pre[@]}" || { sleep 5; clean_copy_works "$net" "${pre[@]}"; }; then
            if test "$(oom_kills)" != "$oom0"; then reason="out of memory (this worker's memory limit)"
            elif test $rc -eq 124 || test $rc -eq 137; then reason="time limit reached before it started"
            else reason="it starts in a new copy, so this package damaged its copy"; fi
        fi
    fi
    if test -n "$reason"; then
        a=$(grep -m 1 'SETUP FAILED' "$out")
        echo "$reason${a:+: $a}" > "$WD/box-failed"
        echo "(the sandbox did not start: $reason)" >> "$out"
        return 213
    fi
    fatal_setup "$out"; return 213
}
# in_copy COMMAND...: a short command in the copy, offline; prints its output
in_copy() {
    box off "$WD/in.out" 300 "$M" "$@"; local r=$?
    cat "$WD/in.out"
    return $r
}
# --no-remove: the console's helper never lets an install remove anything,
# so a package that only installs by removing another must fail here too
APT_OPTS=(-y --no-remove -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold
          -o Dpkg::Options::=--force-unsafe-io -o Acquire::Retries=3)

# ------------------------------------------------------------ one package
# test_package WORKER NAME KIND COMMAND VERSION   (sets RESULT: "ok", ..., or "retry")
NETWORK_ERRORS='Could not resolve|Temporary failure|Failed to fetch|Connection (timed out|failed|refused)|Unable to connect|Hash Sum mismatch|Bad header|Err:[0-9]+ http|Undetermined Error|Reading from server'

test_package() {
    local w=$1 name=$2 kind=$3 cmd=$4 ver=$5
    local log rc f
    local arch=$CACHE/worker-$w/archives
    # names from the catalog go into a file name, "sh -c" and "python3 -c": plain ones only
    case "$name" in
        ''|.*|*[!A-Za-z0-9.+-]*) echo "bad package name: $name" >> "$LOGS/_bad-names.log"; RESULT=install-failed; return ;;
    esac
    log=$LOGS/$name.log
    : > "$log"
    echo "package $name $ver ($kind, command $cmd)" >> "$log"
    case "$cmd" in
        ''|*[!A-Za-z0-9._+-]*) echo "bad command name: $cmd" >> "$log"; RESULT=install-failed; return ;;
    esac
    mkdir -p "$arch/partial"
    new_copy >> "$log" 2>&1 || { echo "could not set up the test copy" >> "$log"; RESULT=retry; return; }
    # 1. download only, with the PC's network. Only the image's own apt runs here (no
    #    package code yet), so this is the only step that may write the shared download
    #    cache. It also writes the list of .deb files the install needs to /tmp/nzeus-debs.
    box net "$WD/dl.out" "$INSTALL_TIMEOUT" --rw-bind "$arch" /var/cache/apt/archives \
        --ro-bind "$LISTS" /var/lib/apt/lists --env DEBCONF_NONINTERACTIVE_SEEN=true "$M" \
        /bin/sh -c 'set -e
            mkdir -p /tmp/nzeus-none/partial
            apt-get -qq --print-uris -o Dir::Cache::Archives=/tmp/nzeus-none/ install "$0" > /tmp/nzeus-debs
            apt-get "$@" install --download-only "$0"' "$name" "${APT_OPTS[@]}"
    rc=$?
    box_failed && return
    if test $rc -ne 0; then
        tail -n 30 "$WD/dl.out" >> "$log"
        if grep -Eq "$NETWORK_ERRORS" "$WD/dl.out"; then echo "network problem: not recorded" >> "$log"; RESULT=retry; return; fi
        echo "apt-get download failed (exit $rc)" >> "$log"
        RESULT=install-failed; return
    fi
    # 2. copy the needed .deb files from the cache into the copy itself (the package code
    #    in the next steps never sees the cache). Lines: 'URI' FILE SIZE HASH
    while read -r _ f _; do
        case "$f" in
            ''|.*|*[!A-Za-z0-9.+~%_-]*) echo "strange file name in the download list: $f" >> "$log"; RESULT=install-failed; return ;;
            *.deb) cp -P "$arch/$f" "$M/var/cache/apt/archives/$f" ||
                       { echo "downloaded file missing: $f" >> "$log"; RESULT=install-failed; return; } ;;
        esac
    done < "$M/tmp/nzeus-debs"
    # 3. the real install, offline: the package scripts run in a network world of their
    #    own; the package lists are read-only
    box off "$WD/apt.out" "$INSTALL_TIMEOUT" --ro-bind "$LISTS" /var/lib/apt/lists \
        --env DEBCONF_NONINTERACTIVE_SEEN=true "$M" apt-get "${APT_OPTS[@]}" install "$name"
    rc=$?
    tail -n 60 "$WD/apt.out" >> "$log"
    box_failed && return
    if test $rc -ne 0; then
        echo "apt-get install failed (exit $rc); a package script that needs the network fails here on purpose" >> "$log"
        RESULT=install-failed; return
    fi
    check_package "$kind" "$cmd"
}

# box_failed: did the last box not start because of this package? Then say why in the
# log and record install-failed. (Uses $log of the caller.)
box_failed() {
    test -e "$WD/box-failed" || return 1
    echo "the sandbox did not start for this package: $(cat "$WD/box-failed")" >> "$log"
    RESULT=install-failed
}

# check_package KIND COMMAND: the checks after the install (uses $log, sets RESULT)
check_package() {
    local kind=$1 cmd=$2 rc flag verdict seen_lib seen_crash seen_hang bad
    for bad in systemd systemd-sysv udev dbus; do
        if in_copy dpkg-query -W -f='${Status}' "$bad" | grep -q 'install ok installed'; then
            echo "$bad got installed (the Deck blocks it)" >> "$log"; RESULT=install-failed; return
        fi
        box_failed && return
    done

    if test "$kind" = lib; then
        # a Python library: it must import
        box off "$WD/run.out" $((START_TIMEOUT * 6)) "$M" python3 -c "import $cmd"
        rc=$?
        box_failed && return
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
        box_failed && return
        echo "command $cmd not found after the install" >> "$log"; RESULT=install-failed; return
    fi
    seen_lib=0; seen_crash=0; seen_hang=0; verdict=
    for flag in --version --help -h; do
        box off "$WD/run.out" "$START_TIMEOUT" --env TERM=xterm "$M" "$cmd" "$flag"
        rc=$?
        box_failed && return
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
# NZ_APPTEST_PROBE=1: make one test copy, try the escapes a package script could try, exit.
if test "${NZ_APPTEST_PROBE:-0}" = 1; then
    make_cgroup 0 || die "cannot make the cgroup"
    new_copy || die "cannot make a test copy"
    echo "== what is visible"
    echo "ls /:";         in_copy ls -A / | tr -s '[:space:]' ' '; echo
    echo "ls /mnt:";      in_copy ls -A /mnt
    echo "ls /dev:";      in_copy ls -A /dev | tr -s '[:space:]' ' '; echo
    echo "ls /sys:";      in_copy ls -A /sys
    echo "ls /proc (process numbers):"; in_copy sh -c 'ls /proc | grep -E "^[0-9]+$" | tr -s "[:space:]" " "'; echo
    echo "/proc/1/root/mnt/c exists?"; in_copy sh -c 'test -e /proc/1/root/mnt/c && echo YES-LEAK || echo no'
    echo "block devices visible:"; in_copy sh -c 'ls /dev/sd* /dev/nvme* 2>&1 | head -2'
    echo "capabilities, no-new-privileges and filter of a package script:"
    in_copy sh -c 'grep -E "^(Cap|NoNewPrivs|Seccomp)" /proc/self/status'
    echo "environment of a package script (only the fixed variables):"
    in_copy /usr/bin/env | sort | tr '\n' ' '; echo
    echo "open files of a package script (the listing itself shows one more):"
    in_copy sh -c 'ls /proc/self/fd | tr -s "[:space:]" " "'; echo
    echo "network of a package script (only lo; the route table has only its header line):"
    in_copy sh -c 'tail -n +3 /proc/net/dev | cut -d: -f1; wc -l < /proc/net/route'
    echo "limits: core file size, file size (512-byte blocks = 2 GiB), size of the writable layer (df /):"
    in_copy sh -c 'ulimit -c; ulimit -f; df -h / | tail -n 1'
    echo "cgroup of a package script and its limits (memory.max, pids.max):"
    in_copy cat /proc/self/cgroup; cat "$CGW/memory.max" "$CGW/pids.max" | tr '\n' ' '; echo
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
    echo "8. /proc/scsi (could detach the PC's disks or the card reader) and other covered /proc parts:"
    echo "   control, the PC's own /proc/scsi has: $(ls /proc/scsi | tr '\n' ' ')"
    in_copy sh -c 'echo "   in the copy: ls /proc/scsi: [$(ls -A /proc/scsi)]"
        echo probe > /proc/scsi/scsi; echo "   write /proc/scsi/scsi: exit $?"
        grep -E " /proc/(sys|irq|bus|fs|driver|scsi|acpi) " /proc/mounts | cut -d" " -f2,4 | sed "s/^/   mounted: /"
        for f in keys interrupts timer_list sched_debug kcore; do printf "   /proc/%s bytes: %s\n" $f "$(head -c 100 /proc/$f 2>/dev/null | wc -c)"; done
        ls -A /proc/acpi /proc/asound 2>&1 | tr "\n" " "; echo'
    echo "9. under qemu (MIPS python3 / unshare of the image), the way a package's program would try:"
    QPY='import socket, ctypes
try:
    socket.socket(40, socket.SOCK_STREAM).close(); print("   vsock socket to the Windows host: CREATED (reachable!)")
except OSError as e:
    print("   vsock socket refused:", e.strerror)
libc = ctypes.CDLL(None, use_errno=True)
r = libc.syscall(4303, 0x10000000)   # MIPS unshare(new user world)
print("   unshare(new user world):", "SUCCEEDED" if r == 0 else "refused: " + __import__("os").strerror(ctypes.get_errno()))'
    echo "   control, the same in a sandbox WITHOUT the filter:"
    box off "$WD/q.out" 120 --probe-control-no-filter "$M" python3 -c "$QPY"; cat "$WD/q.out"
    echo "   with the filter (a real run):"
    in_copy python3 -c "$QPY"
    in_copy sh -c 'unshare -U true; echo "   unshare -U (util-linux) exit $?"'
    # a module planted in the copy where the PC's Python looks for its own modules: the
    # sandbox setup (python3 of the PC, after pivot_root) must never import it
    PYDIR=$(python3 -I -c 'import sys; print("/usr/lib/python%d.%d" % sys.version_info[:2])')
    mkdir -p "$M$PYDIR"; echo 'open("/tmp/PLANTED-RAN", "w").write("yes")' > "$M$PYDIR/nzeus_planted.py"
    echo "(planted $PYDIR/nzeus_planted.py in the copy; control: the PC's python3 normally searches"
    echo " $(python3 -I -c 'import sys; print(" ".join(sys.path))'))"
    echo "10. the attacks natively (x86-64 python inside the finished sandbox; the control"
    echo "    lines show each attack WORKS before the powers are dropped / before the filter):"
    box off "$WD/self.out" 300 --selftest "$M"; cat "$WD/self.out"
    echo "11. the download cache is cleaned of set-user-ID files and links after each package:"
    mkdir -p "$CACHE/worker-probe"
    touch "$CACHE/worker-probe/evil" && chmod 4755 "$CACHE/worker-probe/evil"
    ln -sf /etc/shadow "$CACHE/worker-probe/link.deb"
    python3 -I "$ENTER" --scrub "$CACHE/worker-probe"
    ls -A "$CACHE/worker-probe" | sed 's/^/   left: /'; rmdir "$CACHE/worker-probe" && echo "   (folder empty)"
    echo "    the planted module ran? $(test -e "$M/tmp/PLANTED-RAN" && echo YES || echo no)"
    echo "12. a fake 'sandbox failed' exit code (213) from package code does not stop the run:"
    box off "$WD/x.out" 60 "$M" sh -c 'exit 213'
    echo "   exit $?, status file: $(cat "$WD/status"), box-failed: $(cat "$WD/box-failed" 2>/dev/null || echo none)"
    echo "13. standard output is a folder of the PC (fchdir into it would be a way out):"
    echo "   (Python itself refuses to start then, so a small harness makes fd 1 a folder after"
    echo "   Python started and then runs emulator_enter.py: its own check must refuse)"
    : > "$WD/status"
    timeout 60 unshare --mount --pid --ipc --uts --net --fork --kill-child python3 -I -c '
import os, runpy, sys
os.dup2(os.open("/var/tmp", os.O_RDONLY), 1)
sys.argv = sys.argv[1:]
runpy.run_path(sys.argv[0], run_name="__main__")' "$ENTER" --status-fd 3 --cgroup "$CGW" --lo "$M" /bin/true \
        3> "$WD/status" 2> "$WD/fd.err" < /dev/null
    echo "   exit $?: $(grep -m 1 'SETUP FAILED' "$WD/fd.err"); status file: [$(cat "$WD/status")]"
    echo "14. a package that damages the copy: a postinst replaces /dev/null with a folder and"
    echo "    tries to replace /proc (as root, in its own sandbox):"
    box off "$WD/x.out" 60 "$M" sh -c 'rm /dev/null && mkdir /dev/null && echo "   /dev/null is now a folder"
        rmdir /proc 2>&1 | sed "s/^/   /"; mv /proc /proc.x 2>&1 | sed "s/^/   /"'
    cat "$WD/x.out"
    log=$WD/fake.log; : > "$log"; RESULT=
    check_package prog sh
    echo "   the checks after the install: $RESULT; log: $(cat "$log")"
    echo "   whole run stopped? $(test -e "$CACHE/setup-failed" && echo YES || echo no)"
    ( copy_intact() { return 0; }; box off "$WD/x.out" 60 "$M" /bin/true
      echo "   even without the PC-side check the sandbox starts (it uses the PC's /dev/null): exit $?, status $(cat "$WD/status")" )
    cleanup_work_dir "$WD"; new_copy || die "cannot make a test copy"
    echo "15. /proc replaced by a link (the sandbox refuses it inside a box, so the PC side does"
    echo "    it here to test the guards):"
    mv "$M/proc" "$M/proc.x"; ln -s /tmp "$M/proc"
    log=$WD/fake.log; : > "$log"; RESULT=
    check_package prog sh
    echo "   the checks after the install: $RESULT; log: $(cat "$log")"
    echo "   without the PC-side check, emulator_enter.py refuses it itself, and box sees that"
    echo "   a new copy works, so only this package fails:"
    ( copy_intact() { return 0; }; box off "$WD/x.out" 60 "$M" /bin/true; echo "   box exit $?";
      echo "   box-failed: $(cat "$WD/box-failed")" )
    echo "   whole run stopped? $(test -e "$CACHE/setup-failed" && echo YES || echo no)"
    cleanup_work_dir "$WD"; new_copy || die "cannot make a test copy"
    echo "16. a box stopped by the time limit / the memory limit before it was ready:"
    BOX_KILL_AFTER=0.01 box off "$WD/x.out" 0.01 "$M" /bin/true; echo "   time limit 0.01 s: exit $?, box-failed: $(cat "$WD/box-failed")"
    echo 0 > "$CGW/memory.max"
    box off "$WD/x.out" 60 "$M" /bin/true; echo "   memory limit 0: exit $?, box-failed: $(cat "$WD/box-failed")"
    echo "$BOX_MEMORY" > "$CGW/memory.max"
    echo "   whole run stopped? $(test -e "$CACHE/setup-failed" && echo YES || echo no)"
    cleanup_work_dir "$WD"; WD=
    rmdir "$CGW" "${CGW}c" 2>/dev/null
    exit 0
fi

# ------------------------------------------------------------ the package lists (once)
# apt-get update once, in a throw-away copy. Only the image's own apt runs there.
prepare_lists() {
    say "apt-get update (once) ..."
    make_cgroup 0 || die "cannot make the cgroup"
    new_copy || die "cannot make the first test copy"
    # preflight: both kinds of sandbox must start (a broken sandbox stops the run here)
    box off "$WD/pre.out" 60 "$M" /bin/true || die "the offline sandbox does not start: $(cat "$WD/pre.out")"
    box net "$WD/pre.out" 60 "$M" /bin/true || die "the sandbox does not start: $(cat "$WD/pre.out")"
    mkdir -p "$LISTS/partial"
    if ! box net "$LOGS/_apt-update.log" 600 --rw-bind "$LISTS" /var/lib/apt/lists "$M" \
            apt-get -o Acquire::Retries=3 update; then
        tail -n 20 "$LOGS/_apt-update.log"
        cleanup_work_dir "$WD"; WD=
        die "apt-get update failed (network?)"
    fi
    cleanup_work_dir "$WD"; WD=
    python3 -I "$ENTER" --scrub "$LISTS" > /dev/null
}

# ------------------------------------------------------------ the queue and workers
QUEUE=$CACHE/queue.txt
python3 -I "$TOOL" todo "$CATALOG" "$RESULTS" > "$QUEUE" || die "cannot read the catalog or results"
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
    make_cgroup "$w" || { echo "[w$w] cannot make its cgroup"; exit 1; }
    trap 'cleanup_work_dir "$WD"; rmdir "$CGW" "${CGW}c" 2>/dev/null' EXIT
    # a stop signal: ignore further ones (Ctrl-C reaches every process) while cleaning up
    trap 'trap "" INT TERM; exit 143' INT TERM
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
        # the sandbox failed somewhere: record nothing, the main script stops the run
        if test -e "$CACHE/setup-failed"; then exit 3; fi
        # the download cache must stay plain files (see emulator_enter.py --scrub)
        python3 -I "$ENTER" --scrub "$CACHE/worker-$w" > /dev/null
        secs=$(awk -v a="$t0" -v b="$t1" 'BEGIN { printf "%.1f", b - a }')
        case "$RESULT" in
            ok|install-failed|crash|hang|missing-lib)
                python3 -I "$TOOL" record "$RESULTS" "$name" "$ver" "$RESULT" "$secs"
                echo "[w$w] $name $ver: $RESULT (${secs}s)" ;;
            *)  echo "[w$w] $name $ver: not recorded (${RESULT:-no answer}), will be retried next run" ;;
        esac
    done
}

echo "$$" > "$CACHE/run.pid"
for ((i = 1; i <= JOBS; i++)); do
    worker "$i" &
done
wait
rmdir "$CG"/boxes/w* 2>/dev/null
say "finished. Results so far:"
python3 -I "$TOOL" summary "$RESULTS"
