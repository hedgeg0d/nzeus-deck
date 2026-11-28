"""Tests for nzeus-apps.sh (the App Store's helper), on the PC.

Run: python3 core/deck-modern/tests/test_apps.py
Every program the helper calls (apt-get, dpkg, df, curl, date, nzeus-clock) is a
small fake in a temp folder, put first on PATH. The fakes write down their
arguments and print canned text. Nothing real is installed, no network is used.
"""
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import tempfile
import time
import unittest

HELPERS = Path(__file__).resolve().parents[1]
SCRIPT = HELPERS / "nzeus-apps.sh"

CATALOG = (
    "#nzeus-appstore 1 built=2026-11-28 debian=12.15\n"
    "nethack-console\tgames\tprog\tS\t6000\t3.6\tnethack\t\tRoguelike game\n"
    "ninvaders\tgames\tprog\tT\t200\t0.1\tninvaders\t\tSpace invaders\n"
    "python3-serial\tpython\tlib\tS\t420\t3.5\tserial\t\tSerial port access\n"
)

SOURCES = (
    "deb http://deb.debian.org/debian bookworm main\n"
    "deb http://deb.debian.org/debian bookworm-updates main\n"
    "deb http://security.debian.org/debian-security bookworm-security main\n"
)

# a normal dry run: two packages, one of them pulled in
DRY_OK = (
    "Reading package lists...\n"
    "The following NEW packages will be installed:\n  libextra nethack-console\n"
    "Need to get 1,184 kB/2,000 kB of archives.\n"
    "After this operation, 4,096 kB of additional disk space will be used.\n"
    "Inst libextra (1.0 Debian:12.15/stable [mipsel])\n"
    "Inst nethack-console (3.6 Debian:12.15/stable [mipsel])\n"
    "Conf libextra (1.0 Debian:12.15/stable [mipsel])\n"
    "Conf nethack-console (3.6 Debian:12.15/stable [mipsel])\n"
)

FAKES = {
    # apt-get: dry runs, update and real runs, all driven by files in $FAKE
    "apt-get": r'''#!/bin/sh
echo "apt-get $*" >> "$FAKE/calls"
s=" $* "
reply() {   # NAME: print $FAKE/NAME.txt, exit with $FAKE/NAME.rc
    cat "$FAKE/$1.txt" 2>/dev/null
    exit "$(cat "$FAKE/$1.rc" 2>/dev/null || echo 0)"
}
case "$s" in
*" -s "*)
    case "$s" in
    *" autoremove "*) reply dry-autoremove ;;
    *" remove "*) reply dry-remove ;;
    *" install "*) reply dry-install ;;
    esac ;;
*" update ")
    n=$(cat "$FAKE/update.n" 2>/dev/null || echo 0); n=$((n + 1)); echo "$n" > "$FAKE/update.n"
    if test -f "$FAKE/update$n.txt"; then reply "update$n"; fi
    reply update ;;
*" install "*|*" remove "*|*" autoremove "*)
    test -f "$FAKE/status-fd3.txt" && cat "$FAKE/status-fd3.txt" >&3
    reply real ;;
esac
exit 0
''',
    "dpkg": r'''#!/bin/sh
echo "dpkg $*" >> "$FAKE/calls"
case "$1" in
--audit) cat "$FAKE/audit.txt" 2>/dev/null ;;
-s) exit "$(cat "$FAKE/dpkg-s.rc" 2>/dev/null || echo 0)" ;;
esac
exit 0
''',
    "df": r'''#!/bin/sh
echo "Filesystem 1024-blocks Used Available Capacity Mounted on"
echo "/dev/fake 4000000 1000000 $(cat "$FAKE/free_kb" 2>/dev/null || echo 2000000) 40% /"
''',
    "curl": r'''#!/bin/sh
echo "curl $*" >> "$FAKE/calls"
test -f "$FAKE/curl.fail" && exit 6
if test -f "$FAKE/curl-headers.txt"; then cat "$FAKE/curl-headers.txt"; else
    printf 'HTTP/1.1 200 OK\r\nDate: Sun, 29 Nov 2026 09:00:00 GMT\r\n\r\n'
fi
''',
    "date": r'''#!/bin/sh
case "$1" in
+%Y%m%d) cat "$FAKE/today" 2>/dev/null || echo 20261129 ;;
*) echo "date $*" >> "$FAKE/calls" ;;
esac
''',
    "nzeus-clock": r'''#!/bin/sh
echo "nzeus-clock $*" >> "$FAKE/calls"
''',
}


class Apps(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="deck-apps-test-")
        root = Path(self.temp.name)
        self.root = root
        self.fake = root / "fake"
        self.fake.mkdir()
        bindir = root / "bin"
        bindir.mkdir()
        for name, text in FAKES.items():
            path = bindir / name
            path.write_text(text, newline="\n")
            path.chmod(path.stat().st_mode | stat.S_IEXEC)
        self.deck = root / "deck"
        self.appdir = self.deck / "appstore"
        self.lists = root / "lists"
        self.lists.mkdir()
        self.aptconf = root / "aptconf"
        (root / "catalog.tsv").write_text(CATALOG, newline="\n")
        (root / "sources.list").write_text(SOURCES, newline="\n")
        (root / "image-packages.txt").write_text("bash\ncoreutils\nudev-image-test\nhtop\n", newline="\n")
        self.packages = self.lists / "deb.debian.org_dists_bookworm_main_binary-mipsel_Packages.lz4"
        self.packages.write_text("fake list")
        self.env = dict(
            os.environ,
            PATH=f"{bindir}:{os.environ['PATH']}",
            FAKE=str(self.fake),
            NZ_APPS_CATALOG=str(root / "catalog.tsv"),
            NZ_DECK_DIR=str(self.deck),
            NZ_APPS_LOCK=str(root / "apps.lock"),
            NZ_APPS_UPDATE_LOCK=str(root / "update.lock"),
            NZ_APPS_ROOT=str(root),
            NZ_APPS_IMAGE_PKGS=str(root / "image-packages.txt"),
            NZ_APPS_LISTS=str(self.lists),
            NZ_APPS_SOURCES=str(root / "sources.list"),
            NZ_APPS_APTCONF=str(self.aptconf),
            NZ_APPS_SWAPS=str(root / "swaps"),
            NZ_APPS_ZRAM=str(root / "no-zram-service"),
        )
        (root / "swaps").write_text("/dev/zram0 partition 1\n")
        self.say_fake("dry-install.txt", DRY_OK)

    def tearDown(self):
        self.temp.cleanup()

    # ---- helpers
    def say_fake(self, name, text):
        (self.fake / name).write_text(text, newline="\n")

    def run_apps(self, *args):
        return subprocess.run(["dash", str(SCRIPT), *args], env=self.env,
                              capture_output=True, text=True, timeout=30)

    def calls(self):
        path = self.fake / "calls"
        return path.read_text().splitlines() if path.exists() else []

    def apt_calls(self, ending):
        return [c for c in self.calls() if c.startswith("apt-get ") and c.endswith(ending)]

    def installed(self):
        path = self.appdir / "installed.txt"
        return path.read_text().split() if path.exists() else []

    def set_installed(self, *names):
        self.appdir.mkdir(parents=True, exist_ok=True)
        (self.appdir / "installed.txt").write_text("".join(n + "\n" for n in names), newline="\n")

    def age_lists(self, days):
        stamp = time.time() - days * 86400
        os.utime(self.packages, (stamp, stamp))

    # ---- names
    def test_refuses_name_not_in_catalog(self):
        for command in ("plan", "install", "remove"):
            result = self.run_apps(command, "notinlist")
            self.assertEqual(result.returncode, 1, command)
            self.assertTrue(result.stdout.startswith("error "), result.stdout)
        self.assertEqual(self.calls(), [])

    def test_refuses_odd_characters(self):
        for name in ("a;touch /tmp/x", "../x", "", "-oAPT::x", "Nethack", "x y", "$(id)"):
            for command in ("plan", "install", "remove"):
                with self.subTest(name=name, command=command):
                    result = self.run_apps(command, name)
                    self.assertEqual(result.returncode, 1)
                    self.assertTrue(result.stdout.startswith("error "), result.stdout)
        self.assertEqual(self.calls(), [])

    def test_name_must_match_whole_catalog_name(self):
        # "ninvader" is the start of a row, "nethack.console" would match as a pattern
        for name in ("ninvader", "nethack.console", "python3-seria"):
            self.assertEqual(self.run_apps("plan", name).returncode, 1, name)
        self.assertEqual(self.calls(), [])

    # ---- plan
    def test_plan_reports_sizes(self):
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stdout.split("\n")[:3], ["DOWNLOAD 1184", "SPACE 4096", "EXTRA 1"])
        self.assertFalse([c for c in self.calls() if " -s " not in c and c.endswith("nethack-console")])

    def test_plan_reads_megabytes(self):
        self.say_fake("dry-install.txt",
                      "Need to get 12.5 MB of archives.\n"
                      "After this operation, 25.6 MB of additional disk space will be used.\n"
                      "Inst nethack-console (3.6 x [mipsel])\n")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.stdout.split("\n")[:3], ["DOWNLOAD 12800", "SPACE 26214", "EXTRA 0"])

    def test_plan_refuses_removal(self):
        self.say_fake("dry-install.txt", DRY_OK + "Remv bash [5.2]\n")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertIn("remove", result.stdout)
        self.assertTrue(result.stdout.startswith("error "))

    def test_plan_refuses_blocked(self):
        self.say_fake("dry-install.txt",
                      "The following packages have unmet dependencies:\n"
                      " nethack-console : Depends: udev but it is not going to be installed\n"
                      "E: Unable to correct problems, you have held broken packages.\n")
        self.say_fake("dry-install.rc", "100")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stdout.startswith("error "))
        self.assertIn("blocked", result.stdout)

    def test_plan_refuses_a_program_that_pulls_in_udev(self):
        self.say_fake("dry-install.txt", DRY_OK + "Inst udev (252 x [mipsel])\n")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertIn("blocked", result.stdout)

    # ---- internet and clock
    def test_no_internet(self):
        (self.fake / "curl.fail").write_text("")
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.strip(),
                         "error No internet. Connect to Wi-Fi in Settings, then try again.")
        self.assertEqual(self.apt_calls(" install nethack-console"), [])

    def test_clock_1970_and_no_internet(self):
        self.say_fake("today", "19700101")
        (self.fake / "curl.fail").write_text("")
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.stdout.strip(),
                         "error No internet. Connect to Wi-Fi in Settings, then try again.")
        self.assertFalse([c for c in self.calls() if c.startswith("date ")])

    def test_clock_fixed_from_mirror(self):
        self.say_fake("today", "19700101")
        self.say_fake("curl-headers.txt",
                      "HTTP/1.1 200 OK\r\nServer: x\r\nDate: Sat, 28 Nov 2026 10:05:09 GMT\r\n\r\n")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        calls = self.calls()
        self.assertIn("date -u -s 2026-11-28 10:05:09", calls)
        self.assertIn("nzeus-clock save", calls)
        self.assertLess(calls.index("date -u -s 2026-11-28 10:05:09"), calls.index("nzeus-clock save"))
        # apt only starts after the clock is right
        self.assertLess(calls.index("nzeus-clock save"),
                        min(i for i, c in enumerate(calls) if c.startswith("apt-get")))

    def test_clock_not_touched_when_right(self):
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0)
        self.assertFalse([c for c in self.calls() if c.startswith("date ")])

    def test_mirror_comes_from_sources_list(self):
        self.run_apps("plan", "nethack-console")
        curl = [c for c in self.calls() if c.startswith("curl ")]
        self.assertEqual(len(curl), 1)
        self.assertIn("http://deb.debian.org/debian/", curl[0])

    # ---- space
    def test_card_full(self):
        self.packages.unlink()                 # Debian's list is missing: needs 52 MB more
        self.say_fake("free_kb", "100000")
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.strip(), "error Not enough space: needs 102 MB, 97 MB free.")
        self.assertEqual(self.apt_calls(" update"), [])

    def test_card_full_after_the_dry_run(self):
        self.say_fake("free_kb", "50000")     # list is there; 1184 + 4096 kB + 50 MB are needed
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.stdout.strip(), "error Not enough space: needs 56 MB, 48 MB free.")
        self.assertEqual(self.apt_calls(" install nethack-console"),
                         [c for c in self.apt_calls(" install nethack-console") if " -s " in c])

    # ---- Debian's list
    def test_update_only_when_old(self):
        self.age_lists(2)
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(self.apt_calls(" update"), [])
        self.age_lists(8)
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(len(self.apt_calls(" update")), 1)
        self.packages.unlink()
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(len(self.apt_calls(" update")), 2)

    def test_update_failure_gives_one_reason(self):
        self.packages.unlink()
        self.say_fake("update.txt", "Err:1 http://deb.debian.org/debian bookworm InRelease\n"
                                    "  Could not resolve 'deb.debian.org'\n")
        self.say_fake("update.rc", "100")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.count("error "), 1)
        self.assertIn("did not answer", result.stdout)

    def test_security_notice_not_error(self):
        self.packages.unlink()                 # so "apt-get update" runs too
        notice = ("N: Skipping acquire of configured file 'main/binary-mipsel/Packages' as "
                  "repository 'http://security.debian.org/debian-security bookworm-security "
                  "InRelease' doesn't support architecture 'mipsel'\n")
        self.say_fake("update.txt", "Hit:1 http://deb.debian.org/debian bookworm InRelease\n" + notice)
        self.say_fake("dry-install.txt", DRY_OK + notice)
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertNotIn("error", result.stdout)
        self.assertEqual(result.stdout.strip().split("\n")[-1], "DONE")

    def test_archive_switch(self):
        self.packages.unlink()
        self.say_fake("update1.txt", "Err:1 http://deb.debian.org/debian bookworm Release\n"
                                     "  404  Not Found\n"
                                     "E: The repository 'http://deb.debian.org/debian bookworm "
                                     "Release' does not have a Release file.\n")
        self.say_fake("update1.rc", "100")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(len(self.apt_calls(" update")), 2)          # retried once
        sources = (self.root / "sources.list").read_text()
        self.assertEqual(set(re.findall(r"https?://([^/\s]+)", sources)), {"archive.debian.org"})
        self.assertIn("bookworm main", sources)
        self.assertIn('Check-Valid-Until "false"', (self.aptconf / "91nzeus-archive").read_text())

    def test_archive_switch_only_once(self):
        self.packages.unlink()
        self.say_fake("update.txt", "E: The repository 'http://deb.debian.org/debian bookworm "
                                    "Release' does not have a Release file.\n")
        self.say_fake("update.rc", "100")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(len(self.apt_calls(" update")), 2)
        hosts = set(re.findall(r"https?://([^/\s]+)", (self.root / "sources.list").read_text()))
        self.assertEqual(hosts, {"archive.debian.org"})

    # ---- install
    def test_install_progress_and_record(self):
        self.say_fake("status-fd3.txt",
                      "dlstatus:1:10.0000:Retrieving file 1 of 2\n"
                      "dlstatus:2:100.0000:Retrieving file 2 of 2\n"
                      "pmstatus:dpkg-exec:0.0000:Running dpkg\n"
                      "pmstatus:nethack-console:20.5000:Preparing nethack-console\n"
                      "pmstatus:nethack-console:55.0000:Unpacking nethack-console\n"
                      "pmstatus:nethack-console:100.0000:Installed nethack-console\n")
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        lines = result.stdout.strip().split("\n")
        self.assertEqual(lines[-1], "DONE")
        self.assertLess(lines.index("STEP download"), lines.index("STEP install"))
        after = lines[lines.index("STEP install"):]
        progress = [int(l.split()[1]) for l in after if l.startswith("PROGRESS ")]
        self.assertEqual(progress, [0, 20, 55, 100])
        self.assertEqual(self.installed(), ["nethack-console"])
        # a second install does not write the name twice
        self.assertEqual(self.run_apps("install", "nethack-console").returncode, 0)
        self.assertEqual(self.installed(), ["nethack-console"])
        self.assertTrue((self.appdir / "last.log").exists())

    def test_install_runs_apt_with_status_fd_and_low_priority(self):
        self.run_apps("install", "nethack-console")
        real = [c for c in self.apt_calls(" install nethack-console") if " -s " not in c]
        self.assertEqual(len(real), 1)
        self.assertIn("APT::Status-Fd=3", real[0])
        self.assertIn("-y", real[0])
        self.assertNotIn("--allow-unauthenticated", real[0])
        self.assertNotIn("AllowUnauthenticated", real[0])

    def test_install_failure_gives_one_reason_and_no_record(self):
        self.say_fake("real.rc", "100")
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.count("error "), 1)
        self.assertEqual(self.installed(), [])
        self.assertFalse((self.root / "apps.lock").exists())

    def test_zram_started_when_missing(self):
        (self.root / "swaps").write_text("Filename Type Size Used Priority\n")
        zram = self.root / "zram-service"
        zram.write_text('#!/bin/sh\necho "zram $*" >> "$FAKE/calls"\n')
        zram.chmod(0o755)
        self.env["NZ_APPS_ZRAM"] = str(zram)
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertIn("zram start", self.calls())

    # ---- locks
    def test_lock_held(self):
        lock = self.root / "apps.lock"
        lock.mkdir()
        (lock / "pid").write_text(str(os.getpid()))          # a live owner
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stdout.startswith("error "))
        self.assertRegex(result.stdout, r"(?i)another install or update is running")
        self.assertTrue(lock.exists())                        # not stolen
        self.assertEqual(self.calls(), [])

    def test_stale_lock_is_taken_over(self):
        lock = self.root / "apps.lock"
        lock.mkdir()
        (lock / "pid").write_text("999999")                   # nobody has that number
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertFalse(lock.exists())

    def test_update_running(self):
        (self.root / "update.lock").mkdir()
        for command in ("plan", "install"):
            result = self.run_apps(command, "nethack-console")
            self.assertEqual(result.returncode, 1)
            self.assertRegex(result.stdout, r"(?i)another install or update is running")
        self.assertEqual(self.calls(), [])

    # ---- remove
    def test_remove_only_store_programs(self):
        # not installed by the store
        self.set_installed("ninvaders")
        result = self.run_apps("remove", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stdout.startswith("error "))
        self.assertEqual(self.calls(), [])
        # a dry run that would remove a system package
        self.set_installed("ninvaders", "nethack-console")
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\nRemv htop [3.2]\n")
        result = self.run_apps("remove", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stdout.startswith("error "))
        self.assertEqual([c for c in self.apt_calls(" remove nethack-console") if " -s " not in c], [])
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console"])
        # the ordinary case
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\n")
        self.say_fake("dry-autoremove.txt", "Remv libextra [1.0]\n")
        result = self.run_apps("remove", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.strip(), "DONE")
        self.assertEqual(self.installed(), ["ninvaders"])
        self.assertEqual(len(self.apt_calls(" autoremove")), 2)   # a dry run, then the real one

    def test_remove_skips_autoremove_that_would_touch_the_system(self):
        self.set_installed("nethack-console")
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\n")
        self.say_fake("dry-autoremove.txt", "Remv coreutils [9.1]\n")
        result = self.run_apps("remove", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        real = [c for c in self.apt_calls(" autoremove") if " -s " not in c]
        self.assertEqual(real, [])
        self.assertEqual(self.installed(), [])

    # ---- status and repair
    def test_status_lists_installed_and_broken(self):
        self.set_installed("ninvaders", "python3-serial", "not-in-catalog")
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.split("\n"), ["INSTALLED ninvaders", "INSTALLED python3-serial", ""])
        self.say_fake("audit.txt", "The following packages are only half installed:\n ninvaders\n")
        result = self.run_apps("status")
        self.assertIn("BROKEN", result.stdout.split("\n"))
        self.assertNotIn("not-in-catalog", "".join(c for c in self.calls() if c.startswith("dpkg -s")))

    def test_status_broken(self):
        self.say_fake("audit.txt", "The following packages are in a mess:\n nethack-console\n")
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0)
        self.assertIn("BROKEN", result.stdout.split("\n"))

    def test_status_without_installed_file_is_quiet(self):
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout, "")

    def test_repair(self):
        result = self.run_apps("repair")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.strip(), "DONE")
        calls = self.calls()
        configure = calls.index("dpkg --configure -a")
        fix = [i for i, c in enumerate(calls) if c.startswith("apt-get") and c.endswith("-f install")]
        self.assertEqual(len(fix), 1)
        self.assertLess(configure, fix[0])

    # ---- the script itself
    def test_usage(self):
        result = self.run_apps("nonsense")
        self.assertEqual(result.returncode, 2)

    def test_dash_syntax(self):
        subprocess.run(["dash", "-n", str(SCRIPT)], check=True)
        self.assertNotIn(b"\r", SCRIPT.read_bytes())
        busybox = shutil.which("busybox")
        if busybox:
            subprocess.run([busybox, "sh", "-n", str(SCRIPT)], check=True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
