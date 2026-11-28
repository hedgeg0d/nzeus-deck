#!/usr/bin/env python3
"""Step into a test copy of the Debian root folder and run one command there.

  emulator_enter.py [OPTION...] ROOT COMMAND [ARG...]
  emulator_enter.py --scrub DIR          (no sandbox: clean the apt download cache)

Used by emulator_test.sh, always as:
  unshare --mount --pid --ipc --uts [--net] --fork --kill-child python3 -I emulator_enter.py ...
so this program is the first process of its own new mount, process, IPC and
host-name world (and, for every step that runs package code, its own empty network world).

Options:
  --status-fd N     write "ok" to file N as the very last step before the command starts
  --cgroup DIR      join this cgroup first (its memory.max / pids.max limit everything inside)
  --lo              switch the loopback network card on (in a new, empty network world)
  --ro-bind SRC DST show host folder SRC at DST inside ROOT, read-only (nosuid, nodev, noexec)
  --rw-bind SRC DST the same, writable (only for the apt download step: no package code runs)
  --env NAME=VALUE  one more environment variable for the command (the rest is fixed)
  --selftest        do all the steps, then try the escapes natively instead of running a command
  --probe-control-no-filter   (probe only) skip the system call filter, to show an attack is real

What it does, in order:
  1. joins the cgroup and sets hard limits: no core files, no file bigger than 2 GiB
  2. mounts a fresh /proc (it only shows this new process world) and covers the
     dangerous parts of it (see PROC_*), then the --ro-bind / --rw-bind folders
  3. with --lo: switches the loopback on
  4. pivot_root into ROOT and detaches the old root, so the PC's own folders
     (/mnt/c, /mnt/d, the real /dev ...) no longer exist for this command at all
  5. keeps only the Linux powers in KEEP (drops every other one, up to the
     kernel's last one) and empties the inheritable and ambient sets
  6. standard input = /dev/null of the copy; aborts if standard output or error is
     a folder (a folder of the PC would be a way out); starts a new session so the
     owner's terminal is not reachable
  7. "no new privileges" + a system call filter (seccomp, see seccomp_program)
  8. writes "ok" to the status file, closes every other inherited file (only 0, 1, 2
     stay) and runs the command with a small fixed environment

If anything in steps 1-8 fails, the status file stays empty and emulator_test.sh stops
the whole run (a broken sandbox must never be mistaken for a failed package). The exit
code is not used for that, because a package could fake any exit code.

Python 3 standard library only (ctypes). Linux x86-64 only (the filter is written
for x86-64 system calls; qemu-mipsel is an x86-64 program too, so the MIPS programs'
system calls pass through the same filter after qemu translates them).
"""
import ctypes
import os
import platform
import resource
import socket
import stat
import struct
import sys

SETUP_FAILED = 213

MS_RDONLY, MS_NOSUID, MS_NODEV, MS_NOEXEC = 1, 2, 4, 8
MS_REMOUNT, MS_BIND, MS_REC, MS_PRIVATE = 32, 4096, 16384, 1 << 18
MNT_DETACH = 2
PR_CAPBSET_DROP = 24
PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL = 47, 4
PR_SET_NO_NEW_PRIVS, PR_SET_SECCOMP, SECCOMP_MODE_FILTER = 38, 22, 2

# The only Linux powers (capabilities) a package script keeps. apt, dpkg and the
# maintainer scripts need these to install files as root and switch users:
KEEP = {
    0: "chown", 1: "dac_override", 3: "fowner", 4: "fsetid", 5: "kill",
    6: "setgid", 7: "setuid", 10: "net_bind_service", 31: "setfcap",
}
# Every other one is dropped, up to /proc/sys/kernel/cap_last_cap (also the ones
# this file does not know by name, if a newer kernel adds more).

# /proc parts a root process could misuse (the same list Docker covers):
PROC_NULL = ("kcore", "sysrq-trigger", "keys", "latency_stats", "timer_list",
             "timer_stats", "sched_debug", "interrupts")  # files: covered by /dev/null
PROC_EMPTY = ("scsi", "acpi", "asound")                     # folders: an empty read-only folder
PROC_RDONLY = ("sys", "irq", "bus", "fs", "driver")         # folders: read-only

ENV = {  # the whole environment a command gets (plus --env); nothing of the owner's
    "PATH": "/usr/sbin:/usr/bin:/sbin:/bin:/usr/games",
    "HOME": "/root",
    "LANG": "C.UTF-8",
    "DEBIAN_FRONTEND": "noninteractive",
}

FILE_LIMIT = 2 << 30  # biggest file a package may write (2 GiB)

libc = ctypes.CDLL(None, use_errno=True)
# x86-64 system call numbers used directly
NR_PIVOT_ROOT, NR_CAPSET, NR_OPEN_BY_HANDLE_AT = 155, 126, 304
UL = ctypes.c_ulong


def fail(msg):
    try:  # a plain write: no Python error machinery (it could import modules)
        os.write(2, ("emulator_enter: SETUP FAILED: %s\n" % msg).encode("utf-8", "replace"))
    except OSError:
        pass
    os._exit(SETUP_FAILED)


def check(rc, what):
    if rc != 0:
        fail("%s: %s" % (what, os.strerror(ctypes.get_errno())))


def mount(src, target, fstype, flags, data=None):
    check(libc.mount(src, target, fstype, UL(flags), data),
          "mount %s" % target.decode())


def prctl(*args):
    return libc.prctl(*[UL(a) if isinstance(a, int) else a for a in args])


# ------------------------------------------------------------ the system call filter
AUDIT_ARCH_X86_64 = 0xC000003E
RET_KILL_PROCESS, RET_ALLOW, RET_ERRNO = 0x80000000, 0x7FFF0000, 0x00050000
EPERM, ENOSYS, EPROTONOSUPPORT, EAFNOSUPPORT = 1, 38, 93, 97
CLONE_NEWUSER = 0x10000000

# answered "not there" (ENOSYS): clone3 (its flags cannot be checked, and the C library
# then falls back to clone, which is checked), io_uring (a big, often-attacked kernel part)
FILTER_ENOSYS = {435: "clone3", 425: "io_uring_setup", 426: "io_uring_enter",
                 427: "io_uring_register"}
# answered "not allowed" (EPERM). Most of them also need a dropped power; the filter
# makes sure, and the first ones (kernel key store, userfaultfd, perf, bpf) need none.
FILTER_EPERM = {
    250: "keyctl", 248: "add_key", 249: "request_key", 323: "userfaultfd",
    298: "perf_event_open", 321: "bpf", 304: "open_by_handle_at", 308: "setns",
    165: "mount", 166: "umount2", 155: "pivot_root", 161: "chroot",
    428: "open_tree", 429: "move_mount", 430: "fsopen", 431: "fsconfig",
    432: "fsmount", 433: "fspick", 442: "mount_setattr",
    175: "init_module", 313: "finit_module", 176: "delete_module",
    246: "kexec_load", 320: "kexec_file_load", 169: "reboot",
    167: "swapon", 168: "swapoff", 163: "acct", 103: "syslog", 154: "modify_ldt",
}
# socket(): only these network families. AF_VSOCK (the way to the Windows host, which no
# network world blocks) and every other family are refused, which also stops the kernel
# from loading a module for an unknown family.
AF_ALLOW = {1: "unix", 2: "inet", 10: "inet6", 16: "netlink"}
INET_PROTOCOLS = (0, 1, 6, 17, 58)  # default, icmp, tcp, udp, icmpv6 (others could load modules)
NETLINK_PROTOCOLS = (0, 9)          # route, audit (others could load modules)
# ioctl(): terminal requests that are refused: set line discipline (loads tty modules,
# often attacked), push characters into a terminal, console control
IOCTL_DENY = {0x5423: "TIOCSETD", 0x5412: "TIOCSTI", 0x541C: "TIOCLINUX"}


def seccomp_program():
    """The filter as a list of classic BPF instructions (code, jt, jf, k).
    seccomp_data: nr at byte 0, arch at 4, args[i] at 16 + 8*i (low 32 bits first)."""
    LD, JEQ, JGE, JSET, RET = 0x20, 0x15, 0x35, 0x45, 0x06
    ins, labels = [], {}

    def op(code, k, jt=None, jf=None):  # jt/jf: a label name, or None = next instruction
        ins.append([code, jt, jf, k])

    def label(name):
        labels[name] = len(ins)

    op(LD, 4)                                    # which CPU's system calls?
    op(JEQ, AUDIT_ARCH_X86_64, None, "kill")     # 32-bit x86 calls: kill
    op(LD, 0)                                    # the system call number
    op(JGE, 0x40000000, "kill")                  # x32 calls: kill
    op(JEQ, 41, "socket")                        # socket
    op(JEQ, 53, "socket")                        # socketpair
    op(JEQ, 56, "clone")                         # clone
    op(JEQ, 272, "clone")                        # unshare
    op(JEQ, 16, "ioctl")
    for nr in sorted(FILTER_ENOSYS):
        op(JEQ, nr, "enosys")
    for nr in sorted(FILTER_EPERM):
        op(JEQ, nr, "eperm")
    op(RET, RET_ALLOW)

    label("socket")
    op(LD, 16)                                   # args[0] = family
    op(JEQ, 1, "allow")
    op(JEQ, 2, "inet")
    op(JEQ, 10, "inet")
    op(JEQ, 16, "netlink")
    op(RET, RET_ERRNO | EAFNOSUPPORT)
    label("inet")
    op(LD, 32)                                   # args[2] = protocol
    for p in INET_PROTOCOLS:
        op(JEQ, p, "allow")
    op(RET, RET_ERRNO | EPROTONOSUPPORT)
    label("netlink")
    op(LD, 32)
    for p in NETLINK_PROTOCOLS:
        op(JEQ, p, "allow")
    op(RET, RET_ERRNO | EPROTONOSUPPORT)

    label("clone")
    op(LD, 16)                                   # args[0] = flags
    op(JSET, CLONE_NEWUSER, "eperm")             # a new user world: refused
    op(RET, RET_ALLOW)

    label("ioctl")
    op(LD, 24)                                   # args[1] = request
    for req in sorted(IOCTL_DENY):
        op(JEQ, req, "eperm")
    op(RET, RET_ALLOW)

    label("allow")
    op(RET, RET_ALLOW)
    label("eperm")
    op(RET, RET_ERRNO | EPERM)
    label("enosys")
    op(RET, RET_ERRNO | ENOSYS)
    label("kill")
    op(RET, RET_KILL_PROCESS)

    out = []
    for i, (code, jt, jf, k) in enumerate(ins):
        jt = labels[jt] - i - 1 if jt else 0  # jumps count from the next instruction
        jf = labels[jf] - i - 1 if jf else 0
        assert 0 <= jt < 256 and 0 <= jf < 256
        out.append((code, jt, jf, k))
    return out


class SockFilter(ctypes.Structure):
    _fields_ = [("code", ctypes.c_ushort), ("jt", ctypes.c_ubyte),
                ("jf", ctypes.c_ubyte), ("k", ctypes.c_uint32)]


class SockFprog(ctypes.Structure):
    _fields_ = [("len", ctypes.c_ushort), ("filter", ctypes.POINTER(SockFilter))]


def install_filter():
    """No new privileges, then the filter. Both stay for every program started later."""
    check(prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0), "no_new_privs")
    prog = seccomp_program()
    arr = (SockFilter * len(prog))(*[SockFilter(*i) for i in prog])
    fprog = SockFprog(len(prog), arr)
    check(prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, ctypes.addressof(fprog), 0, 0),
          "install the system call filter")


# ------------------------------------------------------------ helpers
def loopback_up():
    """Switch the loopback network card on (only used in a brand new, empty network world)."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        ifreq = ctypes.create_string_buffer(b"lo".ljust(16, b"\0") + b"\0" * 24)
        check(libc.ioctl(sock.fileno(), 0x8913, ifreq), "read loopback flags")   # SIOCGIFFLAGS
        flags = struct.unpack_from("h", ifreq, 16)[0] | 1                        # IFF_UP
        struct.pack_into("h", ifreq, 16, flags)
        check(libc.ioctl(sock.fileno(), 0x8914, ifreq), "switch loopback on")    # SIOCSIFFLAGS
    finally:
        sock.close()


def status_hex(field):
    for line in open("/proc/self/status"):
        if line.startswith(field + ":"):
            return int(line.split()[1], 16)
    fail("no %s in /proc/self/status" % field)


def bind(src, dst, root, writable):
    """Show host folder src at dst inside the copy (before any package code has run)."""
    if not src.startswith("/var/tmp/nzeus-apptest-") or ".." in src or not os.path.isdir(src):
        fail("bind source must be a folder under /var/tmp/nzeus-apptest-*: %s" % src)
    target = os.path.join(root, dst.lstrip("/"))
    if os.path.realpath(target) != target or not os.path.isdir(target):
        fail("bind target is not a plain folder in the copy: %s" % dst)
    flags = MS_NOSUID | MS_NODEV | MS_NOEXEC | (0 if writable else MS_RDONLY)
    mount(src.encode(), target.encode(), None, MS_BIND)
    mount(None, target.encode(), None, MS_REMOUNT | MS_BIND | flags)


def cover_proc(rb):
    """Cover the risky parts of the new /proc."""
    for name in PROC_NULL:
        p = rb + b"/proc/" + name.encode()
        if os.path.isfile(p):
            mount(b"/dev/null", p, None, MS_BIND)
    for name in PROC_EMPTY:
        p = rb + b"/proc/" + name.encode()
        if os.path.isdir(p):
            mount(b"tmpfs", p, b"tmpfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, b"size=4k")
    for name in PROC_RDONLY:
        p = rb + b"/proc/" + name.encode()
        if os.path.isdir(p):
            mount(p, p, None, MS_BIND | MS_REC)
            mount(None, p, None, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC)


def scrub(top):
    """Make the apt cache folder safe: delete anything that is not a plain file or
    folder (links, device files ...), and every file with set-user/group-ID bits or
    file capabilities. Folders lose their set-ID bits. Returns the number removed."""
    removed = 0
    for dirpath, dirnames, filenames in os.walk(top, followlinks=False):
        for name in dirnames + filenames:
            p = os.path.join(dirpath, name)
            st = os.lstat(p)
            if stat.S_ISDIR(st.st_mode):
                if st.st_mode & (stat.S_ISUID | stat.S_ISGID | stat.S_ISVTX):
                    os.chmod(p, stat.S_IMODE(st.st_mode) & 0o777)
                continue
            bad = not stat.S_ISREG(st.st_mode) or st.st_mode & (stat.S_ISUID | stat.S_ISGID)
            if not bad:
                try:
                    bad = "security.capability" in os.listxattr(p, follow_symlinks=False)
                except OSError:
                    pass
            if bad:
                os.unlink(p)
                removed += 1
        # walk on only into real folders (links were removed above, never followed)
        dirnames[:] = [d for d in dirnames if os.path.isdir(os.path.join(dirpath, d))
                       and not os.path.islink(os.path.join(dirpath, d))]
    return removed


# ------------------------------------------------------------ --selftest
def errno_text():
    return os.strerror(ctypes.get_errno())


def try_vsock():
    try:
        socket.socket(40, socket.SOCK_STREAM).close()  # AF_VSOCK
        return "vsock socket to the Windows host: CREATED (reachable!)"
    except OSError as e:
        return "vsock socket refused: %s" % os.strerror(e.errno)


def try_io_uring():
    params = ctypes.create_string_buffer(120)
    fd = libc.syscall(UL(425), UL(4), params)
    if fd >= 0:
        os.close(fd)
        return "io_uring_setup: SUCCEEDED"
    return "io_uring_setup refused: %s" % errno_text()


def try_keyctl():
    r = libc.syscall(UL(250), UL(0), ctypes.c_long(-3), UL(1))  # the session keyring id
    return "keyctl: SUCCEEDED" if r >= 0 else "keyctl refused: %s" % errno_text()


def try_userfaultfd():
    fd = libc.syscall(UL(323), UL(1))  # UFFD_USER_MODE_ONLY: allowed without powers
    if fd >= 0:
        os.close(fd)
        return "userfaultfd: SUCCEEDED"
    return "userfaultfd refused: %s" % errno_text()


def try_perf():
    attr = bytearray(128)
    struct.pack_into("IIQ", attr, 0, 1, 128, 0)        # software event, size, cpu clock
    struct.pack_into("Q", attr, 40, 1 | 1 << 5 | 1 << 6)  # disabled, no kernel, no hypervisor
    buf = ctypes.create_string_buffer(bytes(attr), 128)
    fd = libc.syscall(UL(298), buf, ctypes.c_long(0), ctypes.c_long(-1), ctypes.c_long(-1), UL(0))
    if fd >= 0:
        os.close(fd)
        return "perf_event_open: SUCCEEDED"
    return "perf_event_open refused: %s" % errno_text()


def try_modify_ldt():
    buf = ctypes.create_string_buffer(16)
    r = libc.syscall(UL(154), UL(0), buf, UL(16))  # read the local descriptor table
    return "modify_ldt: SUCCEEDED" if r >= 0 else "modify_ldt refused: %s" % errno_text()


def try_tiocsetd():
    try:
        fd = os.open("/dev/ptmx", os.O_RDWR | os.O_NOCTTY)
    except OSError as e:
        return "TIOCSETD: no terminal to try on (%s)" % os.strerror(e.errno)
    try:
        r = libc.ioctl(fd, UL(0x5423), ctypes.byref(ctypes.c_int(0)))  # line discipline N_TTY
        return "TIOCSETD: SUCCEEDED" if r == 0 else "TIOCSETD refused: %s" % errno_text()
    finally:
        os.close(fd)


def in_child(fn):
    """Run fn() in a child process (so this process is not changed); exit 0 = it worked."""
    sys.stdout.flush()  # a child must never print this process's unprinted text again
    pid = os.fork()
    if pid == 0:
        os._exit(0 if fn() == 0 else 1)
    return os.waitpid(pid, 0)[1] == 0


def try_unshare_user():
    ok = in_child(lambda: libc.unshare(CLONE_NEWUSER))
    return "unshare(new user world): SUCCEEDED" if ok else "unshare(new user world) refused"


def try_clone_user():
    sys.stdout.flush()
    pid = libc.syscall(UL(56), UL(CLONE_NEWUSER | 17), UL(0), UL(0), UL(0), UL(0))  # | SIGCHLD
    if pid == 0:
        os._exit(0)  # the child: leave at once
    if pid > 0:
        os.waitpid(pid, 0)
        return "clone(new user world): SUCCEEDED"
    return "clone(new user world) refused: %s" % errno_text()


def try_shocker(hostfd):
    """The 'open by inode number' escape: ask for inode 2 (the root folder of an ext4
    disk) through a file we hold on the PC's disk."""
    handle = struct.pack("IiII", 8, 1, 2, 0)  # 8 bytes, type 1 (ino32+gen), inode 2, gen 0
    buf = ctypes.create_string_buffer(handle, 64)
    fd = libc.syscall(UL(NR_OPEN_BY_HANDLE_AT), hostfd, buf, UL(os.O_RDONLY))
    if fd >= 0:
        os.close(fd)
        return "open_by_handle_at SUCCEEDED (the PC's disk root was opened!)"
    return "open_by_handle_at refused: %s" % errno_text()


def try_fork_bomb():
    """Start sleeping children until the cgroup's pids.max refuses (stops at 1100 anyway)."""
    kids = []
    note = "not refused before 1100 processes"
    sys.stdout.flush()
    try:
        while len(kids) < 1100:
            try:
                pid = os.fork()
            except OSError as e:
                note = "refused after %d processes: %s" % (len(kids), os.strerror(e.errno))
                break
            if pid == 0:
                try:
                    os.pause()  # wait until killed
                finally:
                    os._exit(0)
            kids.append(pid)
    finally:
        for pid in kids:
            os.kill(pid, 9)
        for pid in kids:
            os.waitpid(pid, 0)
    return "many processes: " + note


KERNEL_ATTACKS = (try_vsock, try_io_uring, try_keyctl, try_userfaultfd, try_perf,
                  try_modify_ldt, try_tiocsetd, try_unshare_user, try_clone_user)


def selftest(hostfd):
    """Show what a package script could still try, from inside the finished sandbox."""
    print("selftest (inside the sandbox, powers dropped, filter on):")
    print("  escape by inode number, with a file of the PC's disk held open:", try_shocker(hostfd))
    for attack in KERNEL_ATTACKS:
        print("  " + attack())
    print("  module search path in the setup window (sys.path):", sys.path)
    try:
        __import__("nzeus_planted")
        print("  import of a module planted in the copy: IMPORTED (package code ran!)")
    except ImportError as e:
        print("  import of a module planted in the copy refused:", type(e).__name__)
    print("  open files (the listing itself adds one):", sorted(int(n) for n in os.listdir("/proc/self/fd") if int(n) != hostfd))
    for f in ("CapInh", "CapPrm", "CapEff", "CapBnd", "CapAmb", "NoNewPrivs", "Seccomp"):
        print("  %s %s" % (f, [l.split()[1] for l in open("/proc/self/status")
                               if l.startswith(f + ":")][0]))
    try:
        os.open("/dev/tty", os.O_RDWR)
        print("  open /dev/tty: SUCCEEDED (a terminal is reachable!)")
    except OSError as e:
        print("  open /dev/tty refused:", os.strerror(e.errno))
    try:
        os.mknod("/dev/x", stat.S_IFBLK | 0o600, os.makedev(8, 16))
        print("  mknod block device: SUCCEEDED")
    except OSError as e:
        print("  mknod block device refused:", os.strerror(e.errno))
    try:
        os.chroot("/tmp")
        print("  chroot: SUCCEEDED")
    except OSError as e:
        print("  chroot refused:", os.strerror(e.errno))
    rc = libc.mount(b"sysfs", b"/sys", b"sysfs", UL(0), None)
    print("  mount sysfs:", "SUCCEEDED" if rc == 0 else "refused: " + errno_text())
    print("  session leader (own session, no terminal):", os.getsid(0) == os.getpid())
    print("  limits: core files %s, biggest file %s bytes" % (
        resource.getrlimit(resource.RLIMIT_CORE)[1], resource.getrlimit(resource.RLIMIT_FSIZE)[1]))
    print("  " + try_fork_bomb())
    sys.stdout.flush()


# ------------------------------------------------------------ main
def main(argv):
    args = argv[1:]
    if len(args) == 2 and args[0] == "--scrub":
        print("scrub: removed %d unsafe file(s) from %s" % (scrub(args[1]), args[1]))
        return
    lo = selftest_mode = no_filter = False
    status_fd, cgroup, binds, extra_env = None, None, [], {}
    while args and args[0].startswith("--"):
        opt = args.pop(0)
        try:
            if opt == "--lo":
                lo = True
            elif opt == "--selftest":
                selftest_mode = True
            elif opt == "--probe-control-no-filter":
                no_filter = True
            elif opt == "--status-fd":
                status_fd = int(args.pop(0))
            elif opt == "--cgroup":
                cgroup = args.pop(0)
            elif opt in ("--ro-bind", "--rw-bind"):
                binds.append((args.pop(0), args.pop(0), opt == "--rw-bind"))
            elif opt == "--env":
                k, v = args.pop(0).split("=", 1)
                extra_env[k] = v
            else:
                sys.exit(__doc__)
        except (IndexError, ValueError):
            sys.exit(__doc__)
    if platform.machine() != "x86_64":
        fail("this sandbox is written for x86-64 Linux only, not %s" % platform.machine())
    if len(args) < 1 or (len(args) < 2 and not selftest_mode):
        sys.exit(__doc__)
    root = os.path.realpath(args[0])
    cmd = args[1:]
    rb = root.encode()
    # After pivot_root every path means a path in the COPY, which package code controls.
    # So Python must never look for a module from here on (everything is imported at the
    # top of this file): an empty search path.
    sys.path[:] = []
    sys.path_importer_cache.clear()
    # the PC's /dev/null, opened now: the copy's /dev/null could be anything later
    nul = os.open("/dev/null", os.O_RDWR)
    st = os.fstat(nul)
    if not stat.S_ISCHR(st.st_mode) or st.st_rdev != os.makedev(1, 3):
        fail("/dev/null of this PC is not the null device")

    # 1. the cgroup (memory and process limits) and hard resource limits
    if cgroup is not None:
        if not cgroup.startswith("/sys/fs/cgroup/") or ".." in cgroup:
            fail("the cgroup must be a folder under /sys/fs/cgroup: %r" % cgroup)
        try:
            with open(os.path.join(cgroup, "cgroup.procs"), "w") as f:
                f.write("0\n")  # "0" = this process
        except OSError as e:
            fail("join cgroup %s: %s" % (cgroup, os.strerror(e.errno)))
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    resource.setrlimit(resource.RLIMIT_FSIZE, (FILE_LIMIT, FILE_LIMIT))
    # (RLIMIT_NPROC is not used: Linux does not enforce it for root. The cgroup's
    # pids.max is what limits the number of processes.)

    try:
        cap_last = int(open("/proc/sys/kernel/cap_last_cap").read())
    except (OSError, ValueError):
        fail("cannot read cap_last_cap")
    # --selftest only: hold a plain FILE of the PC's disk on purpose, to show the
    # inode-number attack fails even then. (A held FOLDER of the PC would be a real way
    # out - fchdir into it - which is why a real run closes every inherited file and
    # refuses to start when standard output or error is a folder.)
    hostfd = os.open(os.path.realpath(sys.executable), os.O_RDONLY) if selftest_mode else -1

    # 2. nothing we mount from here on may reach the PC's mount tree
    mount(b"none", b"/", None, MS_REC | MS_PRIVATE)
    st = os.lstat(rb + b"/proc")  # a package could have replaced it with a link or a file
    if not stat.S_ISDIR(st.st_mode):
        fail("the copy's /proc is not a plain folder (damaged by a package)")
    mount(b"proc", rb + b"/proc", b"proc", MS_NOSUID | MS_NODEV | MS_NOEXEC)
    cover_proc(rb)
    for src, dst, writable in binds:
        bind(src, dst, root, writable)
    # 3.
    if lo:
        loopback_up()

    # 4. pivot_root(".", "."): the old root ends up under the new one, then is detached
    os.chdir(root)
    check(libc.syscall(UL(NR_PIVOT_ROOT), b".", b"."), "pivot_root")
    check(libc.umount2(b".", MNT_DETACH), "detach the old root")
    os.chdir("/")

    if selftest_mode:
        print("control, before the powers are dropped (shows the attack is real):",
              try_shocker(hostfd))

    # 5. the Linux powers: no way back, the bounding set only shrinks
    for cap in range(cap_last + 1):
        if cap not in KEEP:
            check(prctl(PR_CAPBSET_DROP, cap, 0, 0, 0), "drop capability %d" % cap)
    check(prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0), "clear ambient set")
    # this very process loses the powers too (not only the programs it starts later);
    # permitted and effective become exactly KEEP, inheritable empty
    keep_mask = sum(1 << c for c in KEEP)
    header = struct.pack("Ii", 0x20080522, 0)          # capability version 3, this process
    data = struct.pack("IIIIII", keep_mask & 0xFFFFFFFF, keep_mask & 0xFFFFFFFF, 0,
                       keep_mask >> 32, keep_mask >> 32, 0)
    check(libc.syscall(UL(NR_CAPSET), ctypes.create_string_buffer(header, 8),
                       ctypes.create_string_buffer(data, 24)), "capset")
    for field, want in (("CapBnd", keep_mask), ("CapPrm", keep_mask), ("CapInh", 0)):
        if status_hex(field) != want:
            fail("%s is %x, expected %x" % (field, status_hex(field), want))

    # 6. standard files, own session
    os.dup2(nul, 0)  # standard input: the PC's /dev/null, opened before pivot_root
    for fd in (1, 2):
        try:
            if stat.S_ISDIR(os.fstat(fd).st_mode):
                fail("standard output or error is a folder")
        except OSError:
            os.dup2(nul, fd)  # closed: point it at /dev/null
    if nul > 2:
        os.close(nul)
    try:
        os.setsid()  # no controlling terminal: nothing can type into the owner's shell
    except OSError as e:
        fail("setsid: %s" % os.strerror(e.errno))

    # 7. the system call filter
    if selftest_mode:
        print("control, powers dropped but before the filter (shows each attack is real):")
        for attack in KERNEL_ATTACKS:
            print("  " + attack())
        sys.stdout.flush()
    if not no_filter:
        install_filter()

    # 8. the sandbox is complete: say so, close every other inherited file, run
    if status_fd is not None:
        try:
            os.write(status_fd, b"ok")
        except OSError as e:
            fail("write status: %s" % os.strerror(e.errno))
    keep = {hostfd} if selftest_mode else set()
    for n in sorted(int(x) for x in os.listdir("/proc/self/fd")):
        if n > 2 and n not in keep:
            try:
                os.close(n)
            except OSError:
                pass
    if selftest_mode:
        selftest(hostfd)
        os._exit(0)
    env = dict(ENV, **extra_env)
    try:
        os.execvpe(cmd[0], cmd, env)  # looks cmd[0] up in env's PATH, inside the copy
    except OSError as e:
        sys.stderr.write("emulator_enter: cannot run %s: %s\n" % (cmd[0], os.strerror(e.errno)))
        os._exit(127 if e.errno == 2 else 126)


if __name__ == "__main__":
    try:
        main(sys.argv)
    except BaseException as e:  # any error at all: no Python error display (it imports)
        fail("%s: %s" % (type(e).__name__, e))
