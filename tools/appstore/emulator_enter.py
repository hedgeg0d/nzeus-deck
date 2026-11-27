#!/usr/bin/env python3
"""Step into a test copy of the Debian root folder and run one command there.

  emulator_enter.py [--lo] [--selftest] ROOT COMMAND [ARG...]

Used by emulator_test.sh, always as:
  unshare --mount --pid --ipc --uts [--net] --fork --kill-child python3 emulator_enter.py ROOT COMMAND ...
so this program is the first process of its own new mount, process, IPC and
host-name world (and, for the install and the start checks, its own network world).

What it does, in order:
  1. mounts a fresh /proc (it only shows this new process world) and covers the
     dangerous parts of it (/proc/sysrq-trigger, /proc/kcore, read-only /proc/sys)
  2. with --lo: switches the (otherwise empty) network world's loopback on
  3. pivot_root into ROOT and detaches the old root, so the PC's own folders
     (/mnt/c, /mnt/d, the real /dev ...) no longer exist for this command at all
  4. drops the Linux powers a package script must never have (mount, mknod,
     chroot, raw disk access, reading files by inode number, loading modules,
     rebooting ...) and empties the inheritable and ambient sets
  5. closes every inherited file (only 0, 1, 2 stay), starts a new session so the
     owner's terminal is not reachable, and runs the command

If anything in steps 1-5 fails, this program exits with code 213 and the test run
stops (a broken sandbox must never be mistaken for a failed package).
--selftest: do steps 1-5, print what is still possible, run no command.

Python 3 standard library only (ctypes). Linux x86-64 or arm64.
"""
import ctypes
import os
import platform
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

# Linux capability numbers that are dropped (names for the reader). Everything not
# listed stays: chown, dac_override, fowner, fsetid, kill, setgid, setuid, setpcap,
# net_bind_service, ipc_lock, ipc_owner, sys_nice, audit_write, lease, setfcap.
DROP = {
    2: "dac_read_search", 9: "linux_immutable", 12: "net_admin", 13: "net_raw",
    16: "sys_module", 17: "sys_rawio", 18: "sys_chroot", 19: "sys_ptrace",
    20: "sys_pacct", 21: "sys_admin", 22: "sys_boot", 24: "sys_resource",
    25: "sys_time", 26: "sys_tty_config", 27: "mknod", 30: "audit_control",
    32: "mac_override", 33: "mac_admin", 34: "syslog", 35: "wake_alarm",
    36: "block_suspend", 38: "perfmon", 39: "bpf", 40: "checkpoint_restore",
}

libc = ctypes.CDLL(None, use_errno=True)
MACHINE = platform.machine()
# syscall numbers: pivot_root, name_to_handle_at, open_by_handle_at
CAPSET = {"x86_64": 126, "aarch64": 91}
SYSCALLS = {"x86_64": (155, 303, 304), "aarch64": (41, 264, 265)}.get(MACHINE)


def fail(msg):
    sys.stderr.write("emulator_enter: SETUP FAILED: %s\n" % msg)
    sys.stderr.flush()
    os._exit(SETUP_FAILED)


def check(rc, what):
    if rc != 0:
        fail("%s: %s" % (what, os.strerror(ctypes.get_errno())))


def mount(src, target, fstype, flags, data=None):
    check(libc.mount(src, target, fstype, ctypes.c_ulong(flags), data),
          "mount %s" % target.decode())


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


def shocker(hostfd):
    """The 'open by inode number' escape: ask for inode 2 (the root folder of an ext4
    disk) through a file we hold on the PC's disk. Returns a text line."""
    handle = struct.pack("IiII", 8, 1, 2, 0)  # 8 bytes, type 1 (ino32+gen), inode 2, gen 0
    buf = ctypes.create_string_buffer(handle, 64)
    fd = libc.syscall(SYSCALLS[2], hostfd, buf, os.O_RDONLY)
    if fd >= 0:
        os.close(fd)
        return "open_by_handle_at SUCCEEDED (the PC's disk root was opened!)"
    return "open_by_handle_at refused: %s" % os.strerror(ctypes.get_errno())


def selftest(hostfd):
    """Show what a package script could still try, from inside the finished sandbox."""
    print("selftest (inside the sandbox, powers dropped):")
    print("  escape by inode number, with a file of the PC's disk still open:", shocker(hostfd))
    print("  open files:", sorted(int(n) for n in os.listdir("/proc/self/fd") if int(n) != hostfd))
    for f in ("CapInh", "CapPrm", "CapEff", "CapBnd"):
        print("  %s %016x" % (f, status_hex(f)))
    amb = [l.split()[1] for l in open("/proc/self/status") if l.startswith("CapAmb")]
    print("  CapAmb", amb[0] if amb else "?")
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
    rc = libc.mount(b"sysfs", b"/sys", b"sysfs", ctypes.c_ulong(0), None)
    print("  mount sysfs:", "SUCCEEDED" if rc == 0 else "refused: " + os.strerror(ctypes.get_errno()))
    print("  session leader (own session, no terminal):", os.getsid(0) == os.getpid())


def main(argv):
    args = argv[1:]
    lo = selftest_mode = False
    while args and args[0].startswith("--"):
        opt = args.pop(0)
        if opt == "--lo":
            lo = True
        elif opt == "--selftest":
            selftest_mode = True
        else:
            sys.exit(__doc__)
    if SYSCALLS is None:
        fail("unsupported CPU %s" % MACHINE)
    if len(args) < 1 or (len(args) < 2 and not selftest_mode):
        sys.exit(__doc__)
    root = os.path.realpath(args[0])
    cmd = args[1:]
    rb = root.encode()

    try:
        cap_last = int(open("/proc/sys/kernel/cap_last_cap").read())
    except (OSError, ValueError):
        fail("cannot read cap_last_cap")
    # for --selftest only: a file of the PC's disk kept open on purpose, to prove that
    # even holding one does not help once the powers are gone (never used otherwise)
    hostfd = os.open("/", os.O_RDONLY) if selftest_mode else -1

    # nothing we mount from here on may reach the PC's mount tree
    mount(b"none", b"/", None, MS_REC | MS_PRIVATE)
    mount(b"proc", rb + b"/proc", b"proc", MS_NOSUID | MS_NODEV | MS_NOEXEC)
    for name in (b"sysrq-trigger", b"kcore"):  # cover with /dev/null
        mount(b"/dev/null", rb + b"/proc/" + name, None, MS_BIND)
    for name in (b"sys", b"irq", b"bus"):  # read-only
        p = rb + b"/proc/" + name
        mount(p, p, None, MS_BIND)
        mount(None, p, None, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC)
    if lo:
        loopback_up()

    # pivot_root(".", "."): the old root ends up under the new one, then is detached
    os.chdir(root)
    check(libc.syscall(SYSCALLS[0], b".", b"."), "pivot_root")
    check(libc.umount2(b".", MNT_DETACH), "detach the old root")
    os.chdir("/")

    if selftest_mode:
        print("control, before the powers are dropped (shows the attack is real):",
              shocker(hostfd))

    for cap in sorted(DROP):  # no way back: the bounding set only shrinks
        if cap <= cap_last:
            check(libc.prctl(PR_CAPBSET_DROP, cap, 0, 0, 0), "drop capability %s" % DROP[cap])
    check(libc.prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0), "clear ambient set")
    # this very process loses the powers too (not only the programs it starts later);
    # permitted and effective become what the bounding set still allows, inheritable empty
    keep_mask = status_hex("CapBnd")
    header = struct.pack("Ii", 0x20080522, 0)          # capability version 3, this process
    data = struct.pack("IIIIII", keep_mask & 0xFFFFFFFF, keep_mask & 0xFFFFFFFF, 0,
                       keep_mask >> 32, keep_mask >> 32, 0)
    check(libc.syscall(CAPSET[MACHINE], ctypes.create_string_buffer(header, 8),
                       ctypes.create_string_buffer(data, 24)), "capset")
    if status_hex("CapInh") != 0:
        fail("the inheritable capability set is not empty")

    # no inherited files (log files, lock file, apt cache folders ...): only 0, 1, 2
    keep = {hostfd} if selftest_mode else set()
    for n in sorted(int(x) for x in os.listdir("/proc/self/fd")):
        if n > 2 and n not in keep:
            try:
                os.close(n)
            except OSError:
                pass
    nul = os.open("/dev/null", os.O_RDWR)  # /dev/null of the NEW root as standard input
    os.dup2(nul, 0)
    if nul > 2:
        os.close(nul)
    try:
        os.setsid()  # no controlling terminal: nothing can type into the owner's shell
    except OSError as e:
        fail("setsid: %s" % os.strerror(e.errno))

    if selftest_mode:
        selftest(hostfd)
        return
    os.execv(cmd[0], cmd)


if __name__ == "__main__":
    main(sys.argv)
