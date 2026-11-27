#!/usr/bin/env python3
"""Step into a test copy of the Debian root folder and run one command there.

  emulator_enter.py ROOT COMMAND [ARG...]

Used by emulator_test.sh, always as:
  unshare --mount --pid --fork --kill-child python3 emulator_enter.py ROOT COMMAND ...
so this program is the first process of its own new mount and process world.

What it does, in order:
  1. mounts a fresh /proc (it only shows this new process world) and covers the
     dangerous parts of it (/proc/sysrq-trigger, /proc/kcore, read-only /proc/sys)
  2. pivot_root into ROOT and detaches the old root, so the PC's own folders
     (/mnt/c, /mnt/d, the real /dev ...) no longer exist for this command at all
  3. drops the Linux powers a package script must never have (mount, mknod,
     chroot, raw disk access, loading modules, rebooting ...); the powers apt and
     dpkg need (chown, setuid, dac_override ...) stay
  4. runs the command

Python 3 standard library only (ctypes). Linux x86-64 or arm64.
"""
import ctypes
import os
import platform
import sys

MS_RDONLY, MS_NOSUID, MS_NODEV, MS_NOEXEC = 1, 2, 4, 8
MS_REMOUNT, MS_BIND, MS_REC, MS_PRIVATE = 32, 4096, 16384, 1 << 18
MNT_DETACH = 2
PR_CAPBSET_DROP = 24

# Linux capability numbers that are dropped (names for the reader):
DROP = {
    12: "net_admin", 16: "sys_module", 17: "sys_rawio", 18: "sys_chroot",
    19: "sys_ptrace", 20: "sys_pacct", 21: "sys_admin", 22: "sys_boot",
    24: "sys_resource", 25: "sys_time", 26: "sys_tty_config", 27: "mknod",
    30: "audit_control", 32: "mac_override", 33: "mac_admin", 34: "syslog",
    35: "wake_alarm", 36: "block_suspend", 38: "perfmon", 39: "bpf",
    40: "checkpoint_restore",
}

libc = ctypes.CDLL(None, use_errno=True)
SYS_PIVOT_ROOT = {"x86_64": 155, "aarch64": 41}.get(platform.machine())


def check(rc, what):
    if rc != 0:
        e = ctypes.get_errno()
        sys.exit("emulator_enter: %s failed: %s" % (what, os.strerror(e)))


def mount(src, target, fstype, flags, data=None):
    check(libc.mount(src, target, fstype, ctypes.c_ulong(flags), data),
          "mount %s" % target.decode())


def main(argv):
    if len(argv) < 3 or SYS_PIVOT_ROOT is None:
        sys.exit(__doc__)
    root = os.path.realpath(argv[1])
    cmd = argv[2:]
    rb = root.encode()

    # nothing we mount from here on may reach the PC's mount tree
    mount(b"none", b"/", None, MS_REC | MS_PRIVATE)
    mount(b"proc", rb + b"/proc", b"proc", MS_NOSUID | MS_NODEV | MS_NOEXEC)
    for name in (b"sysrq-trigger", b"kcore"):  # cover with /dev/null
        mount(b"/dev/null", rb + b"/proc/" + name, None, MS_BIND)
    for name in (b"sys", b"irq", b"bus"):  # read-only
        p = rb + b"/proc/" + name
        mount(p, p, None, MS_BIND)
        mount(None, p, None, MS_REMOUNT | MS_BIND | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC)

    # pivot_root(".", "."): the old root ends up under the new one, then is detached
    os.chdir(root)
    check(libc.syscall(SYS_PIVOT_ROOT, b".", b"."), "pivot_root")
    check(libc.umount2(b".", MNT_DETACH), "detach the old root")
    os.chdir("/")

    for cap in sorted(DROP):  # no way back: the bounding set only shrinks
        check(libc.prctl(PR_CAPBSET_DROP, cap, 0, 0, 0), "drop capability %s" % DROP[cap])
    os.execv(cmd[0], cmd)


if __name__ == "__main__":
    main(sys.argv)
