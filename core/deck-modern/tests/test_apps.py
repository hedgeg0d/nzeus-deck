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
    "mplayer\tmedia\tdeck\tS\t323160\t1.5\tmplayer\t\tVideo player for Media\n"
)

SOURCES = (
    "deb http://deb.debian.org/debian bookworm main\n"
    "deb http://deb.debian.org/debian bookworm-updates main\n"
    "deb http://security.debian.org/debian-security bookworm-security main\n"
)

FIXTURES = HELPERS / "tests/fixtures/apt"        # real apt 2.6 output from the console


def fixture(name):
    return (FIXTURES / (name + ".txt")).read_text()


# a normal dry run (apt-get -s): two packages, NO size lines (real apt prints none here)
DRY_OK = fixture("sim-install-ninvaders")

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
    *" -f install "*) reply dry-fix ;;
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
--print-architecture) cat "$FAKE/arch.txt" 2>/dev/null ;;
-s) exit "$(cat "$FAKE/dpkg-s.rc" 2>/dev/null || echo 0)" ;;
--configure) cat "$FAKE/configure.txt" 2>/dev/null; exit "$(cat "$FAKE/configure.rc" 2>/dev/null || echo 0)" ;;
esac
exit 0
''',
    # dpkg-query: a package is installed when it is a line of $FAKE/installed-pkgs.txt,
    # half-installed when it is a line of $FAKE/half-pkgs.txt; the whole list
    # (-f '${Package} ${Status}') is $FAKE/dpkg-list.txt. dpkg itself is installed
    # unless $FAKE/dpkg-missing is there. A name in $FAKE/query-fails.txt (or every
    # name, with $FAKE/query-fails-all) makes it fail: no answer, exit 2.
    "dpkg-query": r'''#!/bin/sh
echo "dpkg-query $*" >> "$FAKE/calls"
case "$*" in *'${Package}'*) cat "$FAKE/dpkg-list.txt" 2>/dev/null; exit 0 ;; esac
for last do :; done
test -e "$FAKE/query-fails-all" && exit 2
grep -Fxq "$last" "$FAKE/query-fails.txt" 2>/dev/null && exit 2
if test "$last" = dpkg && ! test -e "$FAKE/dpkg-missing"; then printf 'install ok installed'; exit 0; fi
if grep -Fxq "$last" "$FAKE/installed-pkgs.txt" 2>/dev/null; then printf 'install ok installed'; exit 0; fi
if grep -Fxq "$last" "$FAKE/half-pkgs.txt" 2>/dev/null; then printf 'install reinstreq half-installed'; exit 0; fi
exit 1
''',
    # grep: the real one, except "grep -Fxv" fails (exit 2) while $FAKE/grep-v-fails is there
    "grep": r'''#!/bin/sh
if test -e "$FAKE/grep-v-fails"; then
    case " $* " in *" -Fxv "*) exit 2 ;; esac
fi
# "grep -Fxq -f LIST FILE" (the system-image checks) fails: always, or for one file
case " $* " in *" -Fxq -f "*)
    test -e "$FAKE/grep-f-fails" && exit 2
    for last do :; done
    test -e "$FAKE/grep-f-fails-on" && case "$last" in *"$(cat "$FAKE/grep-f-fails-on")") exit 2 ;; esac
esac
exec "$REAL_GREP" "$@"
''',
    # apt-cache show: $FAKE/apt-cache.txt (real records), exit $FAKE/apt-cache.rc
    "apt-cache": r'''#!/bin/sh
echo "apt-cache $*" >> "$FAKE/calls"
cat "$FAKE/apt-cache.txt" 2>/dev/null
exit "$(cat "$FAKE/apt-cache.rc" 2>/dev/null || echo 0)"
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
-u) case "$2" in
    +%s) cat "$FAKE/now_s" 2>/dev/null || echo 1795942800 ;;   # = Sun, 29 Nov 2026 09:00:00 GMT
    *) echo "date $*" >> "$FAKE/calls" ;;
    esac ;;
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
            NZ_APPS_DPKG_UPDATES=str(root / "dpkg-updates"),
            NZ_APPS_ARCHIVES=str(root / "archives"),
            NZ_APPS_SYSTEM_ID=str(root / "nzeus-rootfs-release"),   # (none yet: see new_system)
            REAL_GREP=shutil.which("grep"),
            NZ_APPS_ARCH="mipsel",                  # (a HiChip console; NzAppsArch tests arm64)
        )
        (root / "swaps").write_text("/dev/zram0 partition 1\n")
        self.say_fake("dry-install.txt", DRY_OK)
        self.say_fake("apt-cache.txt", fixture("apt-cache-show-ninvaders"))
        self.appdir.mkdir(parents=True)
        self.stamp = self.appdir / "lists-updated"
        self.stamp.write_text("")                  # Debian's list was fetched just now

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

    def real_installs(self, name):
        """The real "apt-get install" calls (not the dry run, not the size question)."""
        return [c for c in self.calls() if c.startswith("apt-get ") and " install " in c + " "
                and c.endswith(" " + name) and " -s " not in c]

    def installed(self):
        path = self.appdir / "installed.txt"
        return path.read_text().split() if path.exists() else []

    def set_installed(self, *names):
        self.appdir.mkdir(parents=True, exist_ok=True)
        (self.appdir / "installed.txt").write_text("".join(n + "\n" for n in names), newline="\n")

    def age_lists(self, days, path=None):
        stamp = time.time() - days * 86400
        path = path or self.stamp
        os.utime(path, (stamp, stamp))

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
        # real "apt-get -s" output has no sizes; they come from apt-cache's records of
        # exactly the versions the dry run lists (libncurses6 88,356 + ninvaders 19,592
        # bytes = 106 KiB; 459 + 57 KiB on the card)
        self.assertNotIn("Need to get", DRY_OK)
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stdout.split("\n")[:3], ["DOWNLOAD 106", "SPACE 516", "EXTRA 1"])
        self.assertIn("apt-cache show --no-all-versions libncurses6=6.4-4 ninvaders=0.1.1-4.1", self.calls())

    def test_plan_never_runs_a_real_install(self):
        # even "--assume-no" installs when apt has nothing to ask (no extra packages)
        self.say_fake("dry-install.txt", "Inst ninvaders (0.1.1-4.1 Debian:12.15/oldstable [mipsel])\n"
                                         "Conf ninvaders (0.1.1-4.1 Debian:12.15/oldstable [mipsel])\n")
        self.assertEqual(self.run_apps("plan", "ninvaders").returncode, 1)   # (1 record asked, 2 given)
        for command in ("plan", "plan"):
            self.say_fake("apt-cache.txt", fixture("apt-cache-show-ninvaders").split("\n\n", 1)[1])
            self.assertEqual(self.run_apps(command, "ninvaders").returncode, 0)
        apt = [c for c in self.calls() if c.startswith("apt-get ")]
        self.assertTrue(apt)
        self.assertFalse([c for c in apt if " -s " not in c and " install " in c + " "])
        self.assertFalse([c for c in self.calls() if "--assume-no" in c])

    def test_plan_sizes_of_an_upgrade_use_the_new_version(self):
        self.say_fake("dry-install.txt", DRY_OK.replace("Inst libncurses6 (", "Inst libncurses6 [6.4-3] ("))
        self.assertEqual(self.run_apps("plan", "ninvaders").returncode, 0)
        self.assertIn("apt-cache show --no-all-versions libncurses6=6.4-4 ninvaders=0.1.1-4.1", self.calls())

    def test_plan_reports_sizes_in_megabytes(self):
        self.say_fake("dry-install.txt", fixture("sim-install-git"))
        self.say_fake("apt-cache.txt", fixture("apt-cache-show-git"))
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.stdout.split("\n")[:3], ["DOWNLOAD 16697", "SPACE 97437", "EXTRA 8"])

    def test_plan_of_an_installed_program_changes_nothing(self):
        self.say_fake("dry-install.txt", fixture("sim-install-htop-installed"))
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.stdout.split("\n")[:3], ["DOWNLOAD 0", "SPACE 0", "EXTRA 0"])

    def test_plan_nothing_to_install_and_not_installed_is_an_error(self):
        self.say_fake("dry-install.txt", fixture("sim-install-htop-installed"))
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stdout.startswith("error "))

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
        self.assertEqual(self.real_installs("nethack-console"), [])

    def test_clock_1970_and_no_internet(self):
        self.say_fake("today", "19700101")
        (self.fake / "curl.fail").write_text("")
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.stdout.strip(),
                         "error No internet. Connect to Wi-Fi in Settings, then try again.")
        self.assertFalse([c for c in self.calls() if c.startswith("date ")])

    def test_clock_hours_behind_on_the_right_day_is_fixed(self):
        # found on the console: right date, 10 hours behind -> apt said
        # "Release file ... is not valid yet" and the install failed
        self.say_fake("now_s", "1795910400")          # 29 Nov 2026 00:00 UTC: 9 hours behind
        self.say_fake("today", "20261129")            # the day check alone would say "fine"
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        calls = self.calls()
        self.assertIn("date -u -s 2026-11-29 09:00:00", calls)
        self.assertLess(calls.index("nzeus-clock save"),
                        min(i for i, c in enumerate(calls) if c.startswith("apt-get")))

    def test_clock_a_little_off_is_left_alone(self):
        self.say_fake("now_s", "1795942770")          # 30 s behind the mirror
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertFalse([c for c in self.calls() if c.startswith("date ")])

    def test_clock_ahead_is_fixed_too(self):
        self.say_fake("now_s", "1795950000")          # 2 hours ahead
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("date -u -s 2026-11-29 09:00:00", self.calls())

    def test_no_date_header_and_old_clock_says_so(self):
        self.say_fake("today", "19700101")
        self.say_fake("curl-headers.txt", "HTTP/1.1 200 OK\r\nServer: x\r\n\r\n")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.strip(), "error The clock is wrong and could not be set.")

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
        self.say_fake("free_kb", "50000")     # list is there; 108 + 528 kB + 50 MB are needed
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.stdout.strip(), "error Not enough space: needs 51 MB, 48 MB free.")
        self.assertEqual(self.real_installs("nethack-console"), [])

    # ---- Debian's list
    def test_update_only_when_old(self):
        self.age_lists(2)
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(self.apt_calls(" update"), [])
        self.age_lists(8)
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(len(self.apt_calls(" update")), 1)
        # a good update renews the stamp, so the next run does not update again
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(len(self.apt_calls(" update")), 1)
        self.stamp.unlink()
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(len(self.apt_calls(" update")), 2)
        self.packages.unlink()
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(len(self.apt_calls(" update")), 3)

    def test_old_list_files_do_not_mean_old_list(self):
        # apt dates its files with the server's time (bookworm on mipsel is frozen)
        self.age_lists(200, self.packages)
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(self.apt_calls(" update"), [])

    def test_failed_update_leaves_no_stamp(self):
        self.stamp.unlink()
        self.say_fake("update.rc", "100")
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 1)
        self.assertFalse(self.stamp.exists())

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

    def test_failed_archive_retry_restores_sources(self):
        self.packages.unlink()
        self.say_fake("update.txt", "E: The repository 'http://deb.debian.org/debian bookworm "
                                    "Release' does not have a Release file.\n")
        self.say_fake("update.rc", "100")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(len(self.apt_calls(" update")), 2)
        self.assertEqual((self.root / "sources.list").read_text(), SOURCES)
        self.assertFalse((self.aptconf / "91nzeus-archive").exists())

    def test_a_single_404_does_not_switch_to_the_archive(self):
        self.packages.unlink()
        self.say_fake("update.txt", "Err:1 http://deb.debian.org/debian bookworm InRelease\n"
                                    "  404  Not Found [IP: 151.101.2.132 80]\n")
        self.say_fake("update.rc", "100")
        result = self.run_apps("plan", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(len(self.apt_calls(" update")), 1)
        self.assertEqual((self.root / "sources.list").read_text(), SOURCES)
        self.assertFalse((self.aptconf / "91nzeus-archive").exists())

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
        real = self.real_installs("nethack-console")
        self.assertEqual(len(real), 1)
        self.assertIn("APT::Status-Fd=3", real[0])
        self.assertIn("-y", real[0])
        self.assertIn("--no-remove", real[0])
        self.assertNotIn("--allow-unauthenticated", real[0])
        self.assertNotIn("AllowUnauthenticated", real[0])

    def test_install_deletes_only_the_package_files_afterwards(self):
        # "apt-get clean" would also delete apt's cache (pkgcache.bin: slow to make again)
        archives = self.root / "archives"
        (archives / "partial").mkdir(parents=True)
        for name in ("a_1.0_mipsel.deb", "b_2.0_all.deb", "lock", "partial/c_1_all.deb"):
            (archives / name).write_text("x")
        cache = self.root / "pkgcache.bin"
        cache.write_text("cache")
        self.assertEqual(self.run_apps("install", "nethack-console").returncode, 0)
        self.assertEqual(sorted(p.name for p in archives.iterdir()), ["lock", "partial"])
        self.assertTrue((archives / "partial/c_1_all.deb").exists())
        self.assertTrue(cache.exists())
        self.assertFalse([c for c in self.calls() if c == "apt-get clean"])

    def test_installed_but_not_recorded_gets_recorded(self):
        # e.g. power cut before the record, a repair, or it came in as a dependency
        self.say_fake("dry-install.txt", fixture("sim-install-htop-installed"))
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        result = self.run_apps("install", "ninvaders")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.strip().split("\n")[-1], "DONE")
        self.assertEqual(self.installed(), ["ninvaders"])
        real = self.real_installs("ninvaders")
        self.assertEqual(len(real), 1)              # apt marks it as installed on purpose

    def test_install_failure_gives_one_reason_and_no_record(self):
        self.say_fake("real.rc", "100")
        result = self.run_apps("install", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.count("error "), 1)
        self.assertEqual(self.installed(), [])
        self.assertFalse((self.root / "apps.lock").exists())

    # ---- Home tiles (home.txt, read by the Deck's Home pages)
    def test_install_gives_a_program_one_home_tile(self):
        (self.appdir / "home.txt").write_text("ninvaders\n", newline="\n")
        self.assertEqual(self.run_apps("install", "nethack-console").returncode, 0)
        self.assertEqual(self.home(), "ninvaders\nnethack-console\n")
        self.assertEqual(self.run_apps("install", "nethack-console").returncode, 0)   # again: still once
        self.assertEqual(self.home(), "ninvaders\nnethack-console\n")
        self.assertFalse((self.appdir / "home.txt.tmp").exists())

    def test_install_makes_home_txt_when_there_is_none(self):
        self.assertEqual(self.run_apps("install", "ninvaders").returncode, 0)
        self.assertEqual(self.home(), "ninvaders\n")

    def test_a_python_library_gets_no_home_tile(self):
        result = self.run_apps("install", "python3-serial")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(self.installed(), ["python3-serial"])
        self.assertIsNone(self.home())

    def test_a_deck_part_gets_no_home_tile(self):
        # MPlayer is installed for Media's videos (kind "deck"): no tile of its own
        result = self.run_apps("install", "mplayer")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(self.installed(), ["mplayer"])
        self.assertIsNone(self.home())

    def test_failed_install_leaves_home_txt_alone(self):
        (self.appdir / "home.txt").write_text("ninvaders\n", newline="\n")
        self.say_fake("real.rc", "100")
        self.assertEqual(self.run_apps("install", "nethack-console").returncode, 1)
        self.assertEqual(self.home(), "ninvaders\n")

    def test_remove_takes_the_home_tile_away(self):
        self.set_installed("ninvaders", "nethack-console")
        (self.appdir / "home.txt").write_text("ninvaders\nnethack-console\n", newline="\n")
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\n")
        result = self.run_apps("remove", "nethack-console")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(self.home(), "ninvaders\n")
        # the last one: an empty home.txt, not a missing or half one
        self.say_fake("dry-remove.txt", "Remv ninvaders [0.1]\n")
        self.assertEqual(self.run_apps("remove", "ninvaders").returncode, 0)
        self.assertEqual(self.home(), "")

    def test_failed_remove_leaves_home_txt_alone(self):
        self.set_installed("nethack-console")
        (self.appdir / "home.txt").write_text("nethack-console\n", newline="\n")
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\n")
        self.say_fake("real.rc", "100")
        self.assertEqual(self.run_apps("remove", "nethack-console").returncode, 1)
        self.assertEqual(self.home(), "nethack-console\n")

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
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\n" + fixture("sim-remove-htop"))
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
        # a program the store installed that a newer list no longer has is "OLD"
        # (found on the console: Atomic Tanks left the list and could not be removed);
        # a damaged line in installed.txt never goes near dpkg
        self.set_installed("ninvaders", "python3-serial", "not-in-catalog", "bad;name")
        self.say_fake("installed-pkgs.txt", "ninvaders\npython3-serial\nnot-in-catalog\n")
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.split("\n"),
                         ["INSTALLED ninvaders", "INSTALLED python3-serial", "OLD not-in-catalog", ""])
        self.say_fake("audit.txt", "The following packages are only half installed:\n ninvaders\n")
        result = self.run_apps("status")
        self.assertIn("BROKEN", result.stdout.split("\n"))
        self.assertNotIn("bad", "".join(c for c in self.calls() if c.startswith("dpkg-query")))

    def test_remove_a_program_that_left_the_list(self):
        self.set_installed("ninvaders", "atanks")
        (self.appdir / "home.txt").write_text("atanks\nninvaders\n", newline="\n")
        self.say_fake("dry-remove.txt", "Remv atanks [6.6]\n")
        result = self.run_apps("plan-remove", "atanks")
        self.assertEqual(result.stdout, "EXTRA 0\n")
        result = self.run_apps("remove", "atanks")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(self.installed(), ["ninvaders"])
        self.assertEqual(self.home(), "ninvaders\n")
        # still never one that is neither in the list nor installed by the store
        self.assertIn("not in the App Store list", self.run_apps("remove", "htop").stdout)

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
        fix = [i for i, c in enumerate(calls) if c.startswith("apt-get") and c.endswith("-f install")
               and " -s " not in c]
        dry = [i for i, c in enumerate(calls) if c.startswith("apt-get -s") and c.endswith("-f install")]
        self.assertEqual(len(fix), 1)
        self.assertEqual(len(dry), 1)
        self.assertLess(configure, dry[0])
        self.assertLess(dry[0], fix[0])

    def test_repair_goes_on_when_a_dependency_never_arrived(self):
        # found on the console: the card filled while dpkg unpacked libicu72, so "an"
        # was unpacked without it. dpkg --configure -a then fails ("dependency
        # problems") and only apt -f install can fix it (it fetches libicu72):
        # the repair must not stop at the first step
        self.say_fake("configure.txt", "dpkg: dependency problems prevent configuration of an:\n"
                                       " an depends on libicu72 (>= 72.1~rc-1~); however:\n"
                                       "  Package libicu72:mipsel is not installed.\n")
        self.say_fake("configure.rc", "1")
        result = self.run_apps("repair")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.strip(), "DONE")
        self.assertEqual(len([c for c in self.calls() if c.startswith("apt-get") and c.endswith("-f install")
                              and " -s " not in c]), 1)

    def test_repair_that_leaves_it_broken_says_so(self):
        # apt -f install ends without an error but dpkg still lists a broken
        # package: never "DONE"
        self.say_fake("configure.rc", "1")
        self.say_fake("audit.txt", "The following packages have been unpacked but not yet configured:\n an\n")
        result = self.run_apps("repair")
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertTrue(result.stdout.startswith("error "), result.stdout)
        self.assertNotIn("DONE", result.stdout)

    def test_repair_never_removes_a_system_package(self):
        self.say_fake("dry-fix.txt", "Remv coreutils [9.1]\nRemv nethack-console [3.6]\n")
        result = self.run_apps("repair")
        self.assertEqual(result.returncode, 1)
        self.assertTrue(result.stdout.startswith("error "), result.stdout)
        self.assertIn("part of the system", result.stdout)
        self.assertFalse([c for c in self.calls() if c.endswith("-f install") and " -s " not in c])
        self.assertFalse((self.root / "apps.lock").exists())

    def test_repair_refuses_any_removal_without_the_system_list(self):
        (self.root / "image-packages.txt").unlink()
        self.say_fake("dry-fix.txt", "Remv nethack-console [3.6]\n")
        result = self.run_apps("repair")
        self.assertEqual(result.returncode, 1)
        self.assertFalse([c for c in self.calls() if c.endswith("-f install") and " -s " not in c])

    def test_repair_may_undo_a_half_installed_store_program(self):
        self.set_installed("ninvaders", "nethack-console")
        (self.appdir / "home.txt").write_text("ninvaders\nnethack-console\n", newline="\n")
        self.say_fake("dry-fix.txt", "Remv nethack-console [3.6]\n")
        result = self.run_apps("repair")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.strip(), "DONE")
        self.assertEqual(self.installed(), ["ninvaders"])
        self.assertEqual(self.home(), "ninvaders\n")

    def test_repair_failure_gives_a_plain_reason(self):
        self.say_fake("dry-fix.txt", "E: Could not get lock /var/lib/dpkg/lock-frontend. "
                                     "It is held by process 4242 (apt)\n")
        self.say_fake("dry-fix.rc", "100")
        result = self.run_apps("repair")
        self.assertEqual(result.stdout.strip(),
                         "error Another program is using the package manager. Close it and try again.")

    # ---- apt stops before it answers (I3)
    def test_plan_with_no_size_answer_fails_plainly(self):
        # apt-cache fails: never "0 MB", never "it is on the card already"
        self.say_fake("apt-cache.txt", "E: The package cache file is corrupted\n")
        self.say_fake("apt-cache.rc", "100")
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.strip(), "error Something went wrong. Details are in nzeus/appstore/last.log.")
        self.assertNotIn("DOWNLOAD", result.stdout)

    def test_plan_after_a_power_cut_points_at_repair(self):
        self.say_fake("dry-install.txt", "E: dpkg was interrupted, you must manually run "
                                         "'dpkg --configure -a' to correct the problem.\n")
        self.say_fake("dry-install.rc", "100")
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.strip(), "error An earlier install was interrupted. Press {back}, then {accept} to repair it.")

    def test_plan_with_a_missing_size_record_is_an_error(self):
        # one record for two packages: the sizes would be too small
        self.say_fake("apt-cache.txt", fixture("apt-cache-show-ninvaders").split("\n\n", 1)[0] + "\n")
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout.strip(), "error Something went wrong. Details are in nzeus/appstore/last.log.")

    def test_install_with_the_lock_held_says_so(self):
        self.say_fake("real.txt", "E: Could not get lock /var/lib/dpkg/lock-frontend. It is held by process 4242 (apt)\n")
        self.say_fake("real.rc", "100")
        result = self.run_apps("install", "ninvaders")
        self.assertEqual(result.stdout.strip().split("\n")[-1],
                         "error Another program is using the package manager. Close it and try again.")

    # ---- the install right after its plan (M1)
    def size_questions(self):
        return [c for c in self.calls() if c.startswith("apt-cache show")]

    def test_install_after_its_plan_does_not_ask_for_sizes_again(self):
        self.assertEqual(self.run_apps("plan", "ninvaders").returncode, 0)
        self.assertEqual(len(self.size_questions()), 1)
        result = self.run_apps("install", "ninvaders")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(len(self.size_questions()), 1)         # not asked again
        self.assertEqual(len([c for c in self.calls() if c.startswith("apt-get -s")]), 2)   # the safety dry run: again
        self.assertFalse((self.appdir / "planned.txt").exists())
        # the space check still uses the plan's sizes
        self.assertEqual(self.run_apps("plan", "ninvaders").returncode, 0)
        self.say_fake("free_kb", "50000")
        result = self.run_apps("install", "ninvaders")
        self.assertEqual(result.stdout.strip(), "error Not enough space: needs 51 MB, 48 MB free.")

    def test_install_without_its_plan_asks_for_sizes(self):
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertEqual(self.run_apps("install", "ninvaders").returncode, 0)
        self.assertEqual(len(self.size_questions()), 2)        # another program's plan: asked
        self.assertEqual(self.run_apps("install", "ninvaders").returncode, 0)
        self.assertEqual(len(self.size_questions()), 3)        # no plan at all: asked

    # ---- dpkg's journal (I4)
    def test_status_broken_when_dpkg_left_journal_files(self):
        updates = self.root / "dpkg-updates"
        updates.mkdir()
        (updates / "tmp.i").write_text("")                    # always there: not a journal file
        self.assertNotIn("BROKEN", self.run_apps("status").stdout.split("\n"))
        (updates / "0003").write_text("Package: ninvaders\n")
        self.assertIn("BROKEN", self.run_apps("status").stdout.split("\n"))

    # ---- removed some other way (I6)
    def home(self):
        path = self.appdir / "home.txt"
        return path.read_text() if path.exists() else None

    def test_status_forgets_programs_removed_outside_the_store(self):
        self.set_installed("ninvaders", "nethack-console", "python3-serial")
        (self.appdir / "home.txt").write_text("ninvaders\nnethack-console\n", newline="\n")
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        self.say_fake("half-pkgs.txt", "python3-serial\n")    # half-installed: kept (repair it)
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.split("\n"), ["INSTALLED ninvaders", ""])
        self.assertEqual(self.installed(), ["ninvaders", "python3-serial"])
        self.assertEqual(self.home(), "ninvaders\n")
        self.assertFalse((self.root / "apps.lock").exists())   # the lock is given back
        self.assertFalse((self.appdir / "gone.txt").exists())

    def test_status_does_not_tidy_when_dpkg_query_fails(self):
        # a crash, no memory, or a damaged dpkg list: no answer is not "removed"
        self.set_installed("ninvaders", "nethack-console", "python3-serial")
        home = "ninvaders\nnethack-console\n"
        (self.appdir / "home.txt").write_text(home, newline="\n")
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        self.say_fake("query-fails.txt", "python3-serial\n")   # one name without an answer
        self.assertEqual(self.run_apps("status").returncode, 0)
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console", "python3-serial"])
        self.assertEqual(self.home(), home)
        (self.fake / "query-fails.txt").unlink()
        (self.fake / "query-fails-all").write_text("")         # every query fails (exit 2)
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0)
        self.assertNotIn("INSTALLED", result.stdout)
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console", "python3-serial"])
        self.assertEqual(self.home(), home)
        (self.fake / "query-fails-all").unlink()
        (self.fake / "dpkg-missing").write_text("")            # dpkg itself looks not installed
        self.run_apps("status")
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console", "python3-serial"])
        self.assertFalse((self.root / "apps.lock").exists())
        (self.fake / "dpkg-missing").unlink()                  # all well again: the two removed ones go
        self.run_apps("status")
        self.assertEqual(self.installed(), ["ninvaders"])
        self.assertEqual(self.home(), "ninvaders\n")

    def test_status_does_not_tidy_while_a_job_runs(self):
        self.set_installed("ninvaders", "nethack-console")
        (self.appdir / "home.txt").write_text("ninvaders\nnethack-console\n", newline="\n")
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        lock = self.root / "apps.lock"
        lock.mkdir()
        (lock / "pid").write_text(str(os.getpid()))          # a live job
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.split("\n"), ["INSTALLED ninvaders", ""])
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console"])
        self.assertEqual(self.home(), "ninvaders\nnethack-console\n")
        self.assertTrue((lock / "pid").exists())             # not touched
        lock_pid = (lock / "pid").read_text()
        self.assertEqual(lock_pid, str(os.getpid()))
        (lock / "pid").unlink()
        lock.rmdir()
        (self.root / "update.lock").mkdir()                    # the Update app is working
        self.run_apps("status")
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console"])

    # ---- a new system (install.bat run again): the programs are offered again
    def new_system(self, built):
        """The system image's name tag (/etc/nzeus-rootfs-release), as apply-overlay.sh writes it."""
        (self.root / "nzeus-rootfs-release").write_text(
            f"NZEUS_ROOTFS=1\nNZEUS_ROOTFS_LAYOUT=1\nNZEUS_ROOTFS_FLAVOUR=debian\nNZEUS_ROOTFS_BUILT={built}\n",
            newline="\n")

    def reinstall_list(self):
        path = self.appdir / "reinstall.txt"
        return path.read_text().split() if path.exists() else []

    def lost(self, stdout):
        return [line[5:] for line in stdout.split("\n") if line.startswith("LOST ")]

    def test_a_new_system_keeps_missing_programs_for_the_offer(self):
        # the store has seen system A; ninvaders and nethack-console were installed
        self.new_system("2026-11-29T10:00:00Z")
        self.set_installed("ninvaders", "nethack-console", "python3-serial")
        (self.appdir / "home.txt").write_text("ninvaders\nnethack-console\n", newline="\n")
        self.say_fake("installed-pkgs.txt", "ninvaders\nnethack-console\npython3-serial\n")
        self.assertEqual(self.lost(self.run_apps("status").stdout), [])
        self.assertEqual((self.appdir / "system-id.txt").read_text(), "NZEUS_ROOTFS_BUILT=2026-11-29T10:00:00Z\n")
        # install.bat again: system B, and apt's programs are gone with the old image
        self.new_system("2026-12-01T08:00:00Z")
        self.say_fake("installed-pkgs.txt", "")
        result = self.run_apps("status")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.split("\n"),
                         ["LOST ninvaders", "LOST nethack-console", "LOST python3-serial", ""])
        self.assertEqual(self.installed(), [], "they are not installed any more")
        self.assertEqual(self.home(), "", "their Home tiles go until they are back")
        self.assertEqual(self.reinstall_list(), ["ninvaders", "nethack-console", "python3-serial"])
        self.assertEqual((self.appdir / "system-id.txt").read_text(), "NZEUS_ROOTFS_BUILT=2026-12-01T08:00:00Z\n")
        self.assertFalse((self.appdir / "lost.txt").exists())
        self.assertFalse((self.root / "apps.lock").exists())
        # asked again each time (until installed or "don't ask again")
        self.assertEqual(self.lost(self.run_apps("status").stdout), ["ninvaders", "nethack-console", "python3-serial"])
        # one installed again: off the list (its tile comes back with it)
        result = self.run_apps("install", "ninvaders")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        self.assertEqual(self.reinstall_list(), ["nethack-console", "python3-serial"])
        self.assertEqual(self.home(), "ninvaders\n")
        result = self.run_apps("status")
        self.assertEqual(result.stdout.split("\n"),
                         ["INSTALLED ninvaders", "LOST nethack-console", "LOST python3-serial", ""])
        # the same system later: a program removed in the Terminal is forgotten as before
        self.say_fake("installed-pkgs.txt", "")
        self.assertEqual(self.lost(self.run_apps("status").stdout), ["nethack-console", "python3-serial"])
        self.assertEqual(self.installed(), [])
        self.assertEqual(self.reinstall_list(), ["nethack-console", "python3-serial"])

    def test_the_last_one_installed_again_empties_the_list(self):
        self.new_system("B")
        (self.appdir / "reinstall.txt").write_text("ninvaders\n", newline="\n")
        self.assertEqual(self.run_apps("install", "ninvaders").returncode, 0)
        self.assertFalse((self.appdir / "reinstall.txt").exists())
        self.say_fake("installed-pkgs.txt", "ninvaders\n")    # (apt put it on the system)
        self.assertEqual(self.run_apps("status").stdout, "INSTALLED ninvaders\n")

    def test_a_removal_in_the_terminal_is_not_a_new_system(self):
        self.new_system("A")
        (self.appdir / "system-id.txt").write_text("NZEUS_ROOTFS_BUILT=A\n", newline="\n")
        self.set_installed("ninvaders", "nethack-console")
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        result = self.run_apps("status")
        self.assertEqual(result.stdout.split("\n"), ["INSTALLED ninvaders", ""])
        self.assertEqual(self.installed(), ["ninvaders"])
        self.assertEqual(self.reinstall_list(), [])

    def test_a_system_without_a_name_tag_is_never_new(self):
        # (no /etc/nzeus-rootfs-release, or no BUILT line in it: as before, forgotten)
        self.set_installed("ninvaders", "nethack-console")
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        self.assertEqual(self.lost(self.run_apps("status").stdout), [])
        self.assertEqual(self.installed(), ["ninvaders"])
        (self.root / "nzeus-rootfs-release").write_text("NZEUS_ROOTFS=1\n", newline="\n")
        self.set_installed("ninvaders", "nethack-console")
        self.assertEqual(self.lost(self.run_apps("status").stdout), [])
        self.assertEqual(self.reinstall_list(), [])
        self.assertFalse((self.appdir / "system-id.txt").exists())
        # ... also after a system that had one (the tag can't be read: not "new")
        (self.appdir / "system-id.txt").write_text("NZEUS_ROOTFS_BUILT=A\n", newline="\n")
        (self.root / "nzeus-rootfs-release").unlink()
        self.set_installed("ninvaders", "nethack-console")
        self.assertEqual(self.lost(self.run_apps("status").stdout), [])
        self.assertEqual(self.installed(), ["ninvaders"])
        self.assertEqual((self.appdir / "system-id.txt").read_text(), "NZEUS_ROOTFS_BUILT=A\n")

    def test_a_store_that_never_noted_its_system_counts_as_new(self):
        # an older helper (1.0 beta 4) never wrote system-id.txt: a card updated from it
        # with install.bat must get the offer too
        self.new_system("B")
        self.set_installed("ninvaders", "nethack-console")
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        result = self.run_apps("status")
        self.assertEqual(result.stdout.split("\n"), ["INSTALLED ninvaders", "LOST nethack-console", ""])
        self.assertEqual(self.installed(), ["ninvaders"])

    def test_a_new_system_skips_programs_the_lists_no_longer_have(self):
        self.new_system("B")
        self.set_installed("ninvaders", "atanks")             # atanks: no longer in the list
        self.say_fake("installed-pkgs.txt", "")
        result = self.run_apps("status")
        self.assertEqual(result.stdout.split("\n"), ["LOST ninvaders", ""])
        self.assertEqual(self.reinstall_list(), ["ninvaders", "atanks"])
        # one that is installed again (by any way the store knows) is not offered
        self.set_installed("ninvaders")
        self.say_fake("installed-pkgs.txt", "ninvaders\n")
        self.assertEqual(self.run_apps("status").stdout, "INSTALLED ninvaders\n")
        self.set_installed()
        self.say_fake("installed-pkgs.txt", "")
        # a damaged line never goes anywhere
        (self.appdir / "reinstall.txt").write_text("bad;name\nninvaders\n\n-x\n", newline="\n")
        self.assertEqual(self.lost(self.run_apps("status").stdout), ["ninvaders"])

    def test_a_new_system_is_not_tidied_when_dpkg_has_no_answer(self):
        self.new_system("B")
        (self.appdir / "system-id.txt").write_text("NZEUS_ROOTFS_BUILT=A\n", newline="\n")
        self.set_installed("ninvaders", "nethack-console")
        self.say_fake("installed-pkgs.txt", "")
        self.say_fake("query-fails.txt", "nethack-console\n")  # one name without an answer
        self.assertEqual(self.lost(self.run_apps("status").stdout), [])
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console"])
        self.assertEqual((self.appdir / "system-id.txt").read_text(), "NZEUS_ROOTFS_BUILT=A\n",
                         "still the old system: the next look finds the new one again")
        (self.fake / "query-fails.txt").unlink()
        self.assertEqual(self.lost(self.run_apps("status").stdout), ["ninvaders", "nethack-console"])

    def test_a_new_system_waits_while_a_job_runs(self):
        self.new_system("B")
        self.set_installed("ninvaders")
        self.say_fake("installed-pkgs.txt", "")
        lock = self.root / "apps.lock"
        lock.mkdir()
        (lock / "pid").write_text(str(os.getpid()))
        self.assertEqual(self.run_apps("status").stdout, "")
        self.assertEqual(self.installed(), ["ninvaders"])
        self.assertFalse((self.appdir / "system-id.txt").exists())
        (lock / "pid").unlink()
        lock.rmdir()
        self.assertEqual(self.lost(self.run_apps("status").stdout), ["ninvaders"])

    def test_forget_lost(self):
        self.new_system("B")
        self.set_installed("ninvaders")
        self.say_fake("installed-pkgs.txt", "")
        self.assertEqual(self.lost(self.run_apps("status").stdout), ["ninvaders"])
        lock = self.root / "apps.lock"
        lock.mkdir()
        (lock / "pid").write_text(str(os.getpid()))
        result = self.run_apps("forget-lost")
        self.assertEqual(result.returncode, 1)
        self.assertIn("Another install or update is running", result.stdout)
        self.assertEqual(self.reinstall_list(), ["ninvaders"])
        (lock / "pid").unlink()
        lock.rmdir()
        result = self.run_apps("forget-lost")
        self.assertEqual((result.returncode, result.stdout), (0, "DONE\n"))
        self.assertEqual(self.reinstall_list(), [])
        self.assertEqual(self.run_apps("status").stdout, "")
        self.assertFalse(lock.exists())
        # it can still be installed from the store as usual
        self.assertEqual(self.run_apps("install", "ninvaders").returncode, 0)

    # ---- the system list on an updated console (I7)
    DPKG_LIST = ("bash install ok installed\nnano deinstall ok config-files\n"
                 "libc6 hold ok installed\ncoreutils install ok installed\ndpkg install ok installed\n")

    def test_system_list_made_before_the_first_install(self):
        image = self.root / "image-packages.txt"
        image.unlink()
        self.say_fake("dpkg-list.txt", self.DPKG_LIST)
        result = self.run_apps("install", "ninvaders")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(image.read_bytes(), b"bash\ncoreutils\ndpkg\nlibc6\n")
        self.assertFalse((self.root / "image-packages.txt.tmp").exists())
        # then removing works, and still never touches the system
        self.say_fake("dry-remove.txt", "Remv ninvaders [0.1]\nRemv coreutils [9.1]\n")
        self.assertIn("break the system", self.run_apps("remove", "ninvaders").stdout)
        self.say_fake("dry-remove.txt", "Remv ninvaders [0.1]\n")
        self.assertEqual(self.run_apps("remove", "ninvaders").stdout.strip(), "DONE")

    def test_system_list_without_dpkg_and_libc6_is_not_made(self):
        image = self.root / "image-packages.txt"
        image.unlink()
        for listing in ("bash install ok installed\nlibc6 install ok installed\n",     # no dpkg
                        "bash install ok installed\ndpkg install ok installed\n",      # no libc6
                        ""):                                                             # nothing
            with self.subTest(listing=listing):
                self.say_fake("dpkg-list.txt", listing)
                self.assertEqual(self.run_apps("plan", "ninvaders").returncode, 0)
                self.assertFalse(image.exists())
                self.assertFalse((self.root / "image-packages.txt.tmp").exists())

    def test_image_checks_fail_closed_when_grep_fails(self):
        # grep's "it failed" (exit 2) must never count as "no system package"
        self.set_installed("nethack-console")
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\n")
        self.say_fake("dry-fix.txt", "Remv nethack-console [3.6]\n")
        (self.fake / "grep-f-fails").write_text("")
        for command in (("plan-remove", "nethack-console"), ("remove", "nethack-console"), ("repair",)):
            with self.subTest(command=command):
                result = self.run_apps(*command)
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertTrue(result.stdout.startswith("error "), result.stdout)
        self.assertFalse([c for c in self.calls() if c.startswith("apt-get ") and " -s " not in c])
        self.assertEqual(self.installed(), ["nethack-console"])
        # an autoremove dry run whose check fails is skipped (the removal itself is done)
        (self.fake / "grep-f-fails").unlink()
        self.say_fake("dry-autoremove.txt", "Remv libextra [1.0]\n")
        self.say_fake("grep-f-fails-on", "autoremoving.txt")
        self.assertEqual(self.run_apps("remove", "nethack-console").stdout.strip(), "DONE")
        self.assertEqual([c for c in self.apt_calls(" autoremove") if " -s " not in c], [])

    def test_system_list_not_made_once_the_store_has_installed_something(self):
        image = self.root / "image-packages.txt"
        image.unlink()
        self.set_installed("nethack-console")
        self.say_fake("dpkg-list.txt", self.DPKG_LIST)
        self.assertEqual(self.run_apps("install", "ninvaders").returncode, 0)
        self.assertFalse(image.exists())
        self.say_fake("dry-remove.txt", "Remv ninvaders [0.1]\n")
        result = self.run_apps("remove", "ninvaders")
        self.assertEqual(result.stdout.strip(), "error The list of system programs is missing.")

    def test_system_list_that_cannot_be_written_keeps_removing_refused(self):
        self.env["NZ_APPS_IMAGE_PKGS"] = str(self.root / "no-such-folder/image-packages.txt")
        self.say_fake("dpkg-list.txt", self.DPKG_LIST)
        result = self.run_apps("install", "ninvaders")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.say_fake("dry-remove.txt", "Remv ninvaders [0.1]\n")
        result = self.run_apps("remove", "ninvaders")
        self.assertEqual(result.stdout.strip(), "error The list of system programs is missing.")
        self.assertEqual(self.installed(), ["ninvaders"])

    # ---- zram switched off in Settings (M3)
    def test_zram_not_started_when_switched_off(self):
        (self.root / "swaps").write_text("Filename Type Size Used Priority\n")
        zram = self.root / "zram-service"
        zram.write_text('#!/bin/sh\necho "zram $*" >> "$FAKE/calls"\n')
        zram.chmod(0o755)
        self.env["NZ_APPS_ZRAM"] = str(zram)
        (self.deck / "zram-off").write_text("")
        self.assertEqual(self.run_apps("plan", "nethack-console").returncode, 0)
        self.assertNotIn("zram start", self.calls())

    # ---- a failed grep keeps installed.txt (M4)
    def test_remove_keeps_installed_txt_when_grep_fails(self):
        self.set_installed("ninvaders", "nethack-console")
        (self.appdir / "home.txt").write_text("ninvaders\nnethack-console\n", newline="\n")
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\n")
        (self.fake / "grep-v-fails").write_text("")
        self.run_apps("remove", "nethack-console")
        self.assertEqual(self.installed(), ["ninvaders", "nethack-console"])     # not emptied
        self.assertEqual(self.home(), "ninvaders\nnethack-console\n")
        self.assertFalse((self.appdir / "installed.txt.tmp").exists())

    # ---- what else a removal takes (M5)
    def test_plan_remove_lists_what_else_goes(self):
        self.set_installed("python3-serial", "nethack-console")
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\nRemv python3-serial [3.5]\n")
        result = self.run_apps("plan-remove", "python3-serial")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(result.stdout.split("\n"), ["EXTRA 1", "ALSO nethack-console", ""])
        self.assertFalse([c for c in self.calls() if c.startswith("apt-get") and " -s " not in c])
        self.assertEqual(self.installed(), ["python3-serial", "nethack-console"])
        self.assertFalse((self.root / "apps.lock").exists())
        self.say_fake("dry-remove.txt", "Remv python3-serial [3.5]\n")
        self.assertEqual(self.run_apps("plan-remove", "python3-serial").stdout, "EXTRA 0\n")

    def test_plan_remove_has_the_same_refusals_as_remove(self):
        self.set_installed("nethack-console")
        self.assertIn("not installed from the App Store", self.run_apps("plan-remove", "ninvaders").stdout)
        self.assertIn("not in the App Store list", self.run_apps("plan-remove", "htop").stdout)
        self.say_fake("dry-remove.txt", "Remv nethack-console [3.6]\nRemv bash [5.2]\n")
        result = self.run_apps("plan-remove", "nethack-console")
        self.assertEqual(result.returncode, 1)
        self.assertIn("break the system", result.stdout)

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



# ---------------------------------------------------------------- NZEUS apps (spec section 13)

import hashlib
import io
import tarfile

NZ_URL = "https://github.com/dev/nzeus-thing/releases/download/v1.0/nzeus-thing-1.0.tar.gz"
NZ_MANIFEST = ("name=nzeus-thing\nversion=1.0\ntitle=Test emulator\ntype=player\n"
               "run=bin/thing -iso {file}\nfiles=.cue .iso\nsystem=psx\nlicense=gpl.txt\n")

# curl, also downloading: "-o FILE URL" copies $FAKE/dl/<the URL's last part> to FILE
NZ_CURL = r'''#!/bin/sh
echo "curl $*" >> "$FAKE/calls"
test -f "$FAKE/curl.fail" && exit 6
out=""; prev=""; last=""
for a in "$@"; do test "$prev" = "-o" && out=$a; prev=$a; last=$a; done
if test -n "$out"; then
    f="$FAKE/dl/${last##*/}"
    test -f "$f" || exit 22
    cp "$f" "$out"; exit 0
fi
if test -f "$FAKE/curl-headers.txt"; then cat "$FAKE/curl-headers.txt"; else
    printf 'HTTP/1.1 200 OK\r\nDate: Sun, 29 Nov 2026 09:00:00 GMT\r\n\r\n'
fi
'''


def make_release(manifest=NZ_MANIFEST, program=True, extra=(), program_data=b"#!/bin/sh\necho thing\n"):
    """A release archive (.tar.gz bytes): nzeus-app.txt, bin/thing (program_data), gpl.txt,
    plus `extra` members: (name, kind, data) with kind "file", "dir", "symlink" or "hardlink"."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz") as tar:
        def add(name, data, mode=0o644):
            info = tarfile.TarInfo(name)
            info.size = len(data)
            info.mode = mode
            tar.addfile(info, io.BytesIO(data))
        if manifest is not None:
            add("nzeus-app.txt", manifest.encode())
        if program:
            d = tarfile.TarInfo("bin")
            d.type = tarfile.DIRTYPE
            d.mode = 0o755
            tar.addfile(d)
            add("bin/thing", program_data, 0o4755)                  # (set-user-ID: must be dropped)
        add("gpl.txt", b"GNU GENERAL PUBLIC LICENSE\n", 0o777)
        for name, kind, data in extra:
            info = tarfile.TarInfo(name)
            if kind == "file":
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
            elif kind == "dir":
                info.type = tarfile.DIRTYPE
                tar.addfile(info)
            else:
                info.type = tarfile.SYMTYPE if kind == "symlink" else tarfile.LNKTYPE
                info.linkname = data
                tar.addfile(info)
    return buf.getvalue()


class NzApps(unittest.TestCase):
    # (the Apps tests' setting up and helpers, without running the Apps tests again)
    tearDown = Apps.tearDown
    say_fake = Apps.say_fake
    run_apps = Apps.run_apps
    calls = Apps.calls
    installed = Apps.installed

    def setUp(self):
        Apps.setUp(self)
        curl = Path(self.env["PATH"].split(":")[0]) / "curl"
        curl.write_text(NZ_CURL, newline="\n")
        self.nzdir = self.root / "data" / "nzapps"          # other apps, and the downloads
        self.games = self.deck / "games"                     # the Games app, players, cores/, saves/
        self.sd = self.root / "sdcard" / "nzeus" / "games"   # roms/SYSTEM, bios (the FAT partition)
        self.nzlist = self.root / "nzeus-apps.tsv"
        self.env.update(NZ_APPS_NZAPPS=str(self.nzlist), NZ_APPS_NZAPP_DIR=str(self.nzdir),
                        NZ_APPS_SD_GAMES=str(self.sd))
        self.app = self.games / "nzeus-thing"                # (a player goes here)
        (self.fake / "dl").mkdir()
        self.publish(make_release())

    def publish(self, data, url=NZ_URL, version="1.0", sha=None, size_kb=None, name="nzeus-thing"):
        """Put a release "on GitHub" (the fake curl's folder) and pin it in nzeus-apps.tsv."""
        (self.fake / "dl" / url.rsplit("/", 1)[1]).write_bytes(data)
        sha = sha or hashlib.sha256(data).hexdigest()
        size_kb = size_kb if size_kb is not None else len(data) // 1024 + 1
        row = "\t".join([name, "games", version, str(size_kb), url, sha, "dev", "GPL-3.0",
                         "Test emulator for the console"])
        self.nzlist.write_text("#nzeus-apps 1\n" + row + "\n", newline="\n")

    def leftovers(self):
        """Anything an install left in the apps folder besides finished apps."""
        if not self.nzdir.exists():
            return []
        return sorted(p.name for p in self.nzdir.iterdir() if p.name.startswith("."))

    def downloads(self):
        return [c for c in self.calls() if c.startswith("curl ") and " -o " in c]

    def test_plan_and_install_a_good_release(self):
        plan = self.run_apps("plan", "nzeus-thing")
        self.assertEqual(plan.returncode, 0, plan.stdout)
        self.assertIn("EXTRA 0", plan.stdout)
        self.assertIn("DOWNLOAD ", plan.stdout)
        result = self.run_apps("install", "nzeus-thing")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("STEP download", result.stdout)
        self.assertTrue(result.stdout.rstrip().endswith("DONE"), result.stdout)
        app = self.app
        self.assertTrue((app / "nzeus-app.txt").is_file(), "a player goes into games/NAME")
        mode = (app / "bin/thing").stat().st_mode
        self.assertEqual(mode & 0o7777, 0o755, "the program runs, and is not set-user-ID")
        self.assertEqual((app / "gpl.txt").stat().st_mode & 0o7777, 0o644, "nothing else runs")
        self.assertTrue((self.sd / "roms/psx/PUT-YOUR-GAMES-HERE.txt").is_file(), "games: the card's big partition")
        self.assertTrue((self.sd / "bios/PUT-BIOS-FILES-HERE.txt").is_file())
        self.assertTrue((self.games / "saves/psx").is_dir(), "saves: on /data")
        self.assertEqual(self.installed(), ["nzeus-thing"])
        home = self.appdir / "home.txt"
        self.assertFalse(home.exists() and "nzeus-thing" in home.read_text().split(),
                         "a player gets no Home tile (the Games app opens it)")
        self.assertEqual(self.leftovers(), [])
        self.assertEqual([c for c in self.calls() if c.startswith("apt-get ")], [], "apt is never used")
        self.assertEqual(len(self.downloads()), 1)
        self.assertIn(NZ_URL, self.downloads()[0])
        status = self.run_apps("status")
        self.assertIn("INSTALLED nzeus-thing", status.stdout)
        self.assertNotIn("NEWER", status.stdout)

    def test_wrong_checksum_is_refused(self):
        self.publish(make_release(), sha="0" * 64)
        result = self.run_apps("install", "nzeus-thing")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not the version that was tested", result.stdout)
        self.assertFalse(self.app.exists())
        self.assertEqual(self.leftovers(), [])
        self.assertEqual(self.installed(), [])
        self.assertFalse((self.sd / "roms").exists())

    def test_only_a_pinned_github_release_address(self):
        bad = [
            "https://github.com/dev/nzeus-thing/releases/latest/download/nzeus-thing-1.0.tar.gz",
            "http://github.com/dev/nzeus-thing/releases/download/v1.0/nzeus-thing-1.0.tar.gz",
            "https://example.com/dev/nzeus-thing/releases/download/v1.0/nzeus-thing-1.0.tar.gz",
            "https://github.com/dev/nzeus-thing/archive/refs/heads/main.tar.gz",
            "https://github.com/dev/nzeus-thing/releases/download/../x/nzeus-thing-1.0.tar.gz",
            "https://github.com/dev/nzeus-thing/releases/download/v1.0/a;b.tar.gz",
        ]
        for url in bad:
            with self.subTest(url=url):
                self.publish(make_release(), url=url)
                result = self.run_apps("install", "nzeus-thing")
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("damaged", result.stdout)
                self.assertEqual(self.downloads(), [])

    def test_a_damaged_row_is_refused(self):
        for sha, size, version in (("abc", "10", "1.0"), ("A" * 64, "10", "1.0"), ("0" * 64, "ten", "1.0"),
                                   ("0" * 64, "10", "1.0;x")):
            with self.subTest(sha=sha, size=size, version=version):
                row = "\t".join(["nzeus-thing", "games", version, size, NZ_URL, sha, "dev", "GPL-3.0", "x"])
                self.nzlist.write_text("#nzeus-apps 1\n" + row + "\n", newline="\n")
                result = self.run_apps("install", "nzeus-thing")
                self.assertEqual(result.returncode, 1)
                self.assertIn("damaged", result.stdout)
        self.assertEqual(self.downloads(), [])

    def test_a_row_with_parts_installs(self):
        """The optional 10th field (parts: the store's page only) is not damage."""
        data = make_release()
        (self.fake / "dl" / NZ_URL.rsplit("/", 1)[1]).write_bytes(data)
        row = "\t".join(["nzeus-thing", "games", "1.0", str(len(data) // 1024 + 1), NZ_URL,
                         hashlib.sha256(data).hexdigest(), "dev", "GPL-3.0", "x", "nzeus-other"])
        self.nzlist.write_text("#nzeus-apps 1\n" + row + "\n", newline="\n")
        result = self.run_apps("install", "nzeus-thing")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertTrue((self.app / "nzeus-app.txt").is_file())
        self.nzlist.write_text("#nzeus-apps 1\n" + row + "\textra\n", newline="\n")
        result = self.run_apps("plan", "nzeus-thing")
        self.assertEqual(result.returncode, 1)
        self.assertIn("damaged", result.stdout, "11 fields are still damage")

    def test_unsafe_archives_are_refused_and_leave_nothing(self):
        cases = {
            "a link": make_release(extra=[("evil", "symlink", "/etc/passwd")]),
            "a hard link": make_release(extra=[("evil", "hardlink", "gpl.txt")]),
            "..": make_release(extra=[("../escape.txt", "file", b"x")]),
            "a path inside ..": make_release(extra=[("bin/../../escape.txt", "file", b"x")]),
            "an absolute path": make_release(extra=[("/tmp/escape.txt", "file", b"x")]),
            "no program": make_release(program=False),
            "no description": make_release(manifest=None),
            "the wrong name": make_release(manifest=NZ_MANIFEST.replace("name=nzeus-thing", "name=other")),
            "the wrong version": make_release(manifest=NZ_MANIFEST.replace("version=1.0", "version=0.9")),
            "a program outside": make_release(manifest=NZ_MANIFEST.replace("run=bin/thing", "run=/bin/sh")),
            "a bad system name": make_release(manifest=NZ_MANIFEST.replace("system=psx", "system=../x")),
            "an unknown type": make_release(manifest=NZ_MANIFEST.replace("type=player", "type=driver")),
            "not an archive": b"this is not a tar.gz file at all",
        }
        for what, data in cases.items():
            with self.subTest(what=what):
                self.publish(data)
                result = self.run_apps("install", "nzeus-thing")
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertTrue(result.stdout.splitlines()[-1].startswith("error "), result.stdout)
                self.assertFalse(self.app.exists(), what)
                self.assertFalse((self.nzdir / "nzeus-thing").exists(), what)
                self.assertEqual(self.leftovers(), [], what)
                self.assertEqual(self.installed(), [], what)
                self.assertFalse((self.root / "escape.txt").exists())
                self.assertFalse(Path("/tmp/escape.txt").exists())

    def test_too_big_is_refused_before_downloading(self):
        self.publish(make_release(), size_kb=65537)
        result = self.run_apps("plan", "nzeus-thing")
        self.assertEqual(result.returncode, 1)
        self.assertIn("too big", result.stdout)
        self.assertEqual(self.downloads(), [])

    def test_no_internet_and_no_space(self):
        (self.fake / "curl.fail").write_text("")
        result = self.run_apps("plan", "nzeus-thing")
        self.assertIn("No internet", result.stdout)
        (self.fake / "curl.fail").unlink()
        self.say_fake("free_kb", "1000")
        result = self.run_apps("install", "nzeus-thing")
        self.assertIn("Not enough space", result.stdout)
        self.assertEqual(self.downloads(), [])

    def test_a_debian_name_is_not_an_nzeus_app(self):
        self.publish(make_release(), name="ninvaders")
        result = self.run_apps("plan", "ninvaders")
        self.assertEqual(result.returncode, 1)
        self.assertIn("damaged", result.stdout)

    def test_newer_pinned_version_then_update(self):
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)
        url2 = NZ_URL.replace("1.0", "1.1")
        self.publish(make_release(manifest=NZ_MANIFEST.replace("version=1.0", "version=1.1")),
                     url=url2, version="1.1")
        status = self.run_apps("status")
        self.assertIn("INSTALLED nzeus-thing", status.stdout)
        self.assertIn("NEWER nzeus-thing", status.stdout)
        result = self.run_apps("install", "nzeus-thing")
        self.assertEqual(result.returncode, 0, result.stdout)
        text = (self.app / "nzeus-app.txt").read_text()
        self.assertIn("version=1.1", text)
        self.assertEqual(self.leftovers(), [])
        self.assertNotIn("NEWER", self.run_apps("status").stdout)
        self.assertEqual(self.installed(), ["nzeus-thing"])

    def test_a_failed_update_keeps_the_old_version(self):
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)
        self.publish(make_release(program=False), url=NZ_URL.replace("1.0", "1.1"), version="1.1")
        result = self.run_apps("install", "nzeus-thing")
        self.assertEqual(result.returncode, 1)
        self.assertIn("version=1.0", (self.app / "nzeus-app.txt").read_text())
        self.assertTrue((self.app / "bin/thing").is_file())

    def test_remove_keeps_the_users_games(self):
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)
        game = self.sd / "roms/psx/my game.cue"
        game.write_text("my own game")
        bios = self.sd / "bios/scph1001.bin"
        bios.write_text("my own BIOS")
        save = self.games / "saves/psx/card1.mcd"
        save.write_text("my own save")
        plan = self.run_apps("plan-remove", "nzeus-thing")
        self.assertEqual(plan.returncode, 0, plan.stdout)
        self.assertIn("EXTRA 0", plan.stdout)
        result = self.run_apps("remove", "nzeus-thing")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertFalse(self.app.exists())
        self.assertTrue(game.is_file() and bios.is_file() and save.is_file(),
                        "the user's games, BIOS files and saves are kept")
        self.assertEqual(self.installed(), [])
        self.assertEqual([c for c in self.calls() if c.startswith("apt-get ")], [])

    def test_an_app_that_left_the_list_is_old_and_removable(self):
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)
        self.nzlist.write_text("#nzeus-apps 1\n", newline="\n")
        self.assertIn("OLD nzeus-thing", self.run_apps("status").stdout)
        result = self.run_apps("remove", "nzeus-thing")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertFalse(self.app.exists())

    def test_status_forgets_an_app_deleted_by_hand(self):
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)
        shutil.rmtree(self.app)
        status = self.run_apps("status")
        self.assertNotIn("nzeus-thing", status.stdout)
        self.assertEqual(self.installed(), [])

    def test_a_new_system_offers_an_app_whose_folder_is_gone(self):
        # (NZEUS apps live on /data, which install.bat keeps; if one is gone after a
        # new system anyway, it is offered again like a Debian program)
        Apps.new_system(self, "A")
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)
        self.assertIn("INSTALLED nzeus-thing", self.run_apps("status").stdout)
        Apps.new_system(self, "B")
        self.assertIn("INSTALLED nzeus-thing", self.run_apps("status").stdout, "kept on /data: still installed")
        Apps.new_system(self, "C")
        shutil.rmtree(self.app)
        status = self.run_apps("status")
        self.assertEqual(Apps.lost(self, status.stdout), ["nzeus-thing"])
        self.assertEqual(self.installed(), [])
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)
        self.assertEqual(Apps.lost(self, self.run_apps("status").stdout), [])

    def test_only_store_installed_apps_are_removed(self):
        self.app.mkdir(parents=True)
        (self.app / "nzeus-app.txt").write_text("name=nzeus-thing\n")
        result = self.run_apps("remove", "nzeus-thing")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not installed from the App Store", result.stdout)
        self.assertTrue(self.app.exists())

    def install_as(self, type_line, program=True):
        manifest = NZ_MANIFEST.replace("type=player\n", type_line)
        self.publish(make_release(manifest=manifest, program=program))
        return self.run_apps("install", "nzeus-thing")

    def home_tiles(self):
        home = self.appdir / "home.txt"
        return home.read_text().split() if home.exists() else []

    def test_the_games_app_goes_into_games_and_gets_a_home_tile(self):
        result = self.install_as("type=hub\n")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertTrue((self.games / "nzeus-thing" / "nzeus-app.txt").is_file())
        self.assertEqual(self.home_tiles(), ["nzeus-thing"])
        self.assertTrue((self.sd / "bios").is_dir() and (self.games / "saves").is_dir())

    def test_a_core_goes_into_cores_needs_no_program_and_gets_no_tile(self):
        result = self.install_as("type=core\n", program=False)
        self.assertEqual(result.returncode, 0, result.stdout)
        core = self.games / "cores" / "nzeus-thing"
        self.assertTrue((core / "nzeus-app.txt").is_file())
        self.assertFalse([f for f in core.rglob("*") if f.is_file() and f.stat().st_mode & 0o111],
                         "nothing in a core is runnable")
        self.assertEqual(self.home_tiles(), [])
        self.assertIn("INSTALLED nzeus-thing", self.run_apps("status").stdout)
        self.assertEqual(self.run_apps("remove", "nzeus-thing").returncode, 0)
        self.assertFalse(core.exists())

    def test_an_app_without_a_type_goes_into_nzapps_with_a_tile(self):
        result = self.install_as("")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertTrue((self.nzdir / "nzeus-thing" / "nzeus-app.txt").is_file())
        self.assertEqual(self.home_tiles(), ["nzeus-thing"])

    def test_an_update_that_changes_type_moves_it(self):
        self.assertEqual(self.run_apps("install", "nzeus-thing").returncode, 0)      # a player
        url2 = NZ_URL.replace("1.0", "1.1")
        manifest = NZ_MANIFEST.replace("version=1.0", "version=1.1").replace("type=player", "type=app")
        self.publish(make_release(manifest=manifest), url=url2, version="1.1")
        result = self.run_apps("install", "nzeus-thing")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertFalse(self.app.exists())
        self.assertIn("version=1.1", (self.nzdir / "nzeus-thing" / "nzeus-app.txt").read_text())
        self.assertEqual(self.leftovers(), [])

    def test_the_games_folders_own_names_are_refused(self):
        for name in ("saves", "cores", "roms", "bios"):
            with self.subTest(name=name):
                self.publish(make_release(), name=name)
                result = self.run_apps("install", name)
                self.assertEqual(result.returncode, 1)
                self.assertIn("damaged", result.stdout)
        self.assertEqual(self.downloads(), [])


class RepoList(unittest.TestCase):
    """The repository's own core/deck-modern/appstore/nzeus-apps.tsv (hand-kept by the
    owner): what the console's helper and the Deck would take as damage is caught here,
    on the PC, for every processor type at once."""
    ARCHES = {"mipsel", "arm64", "all"}

    def test_the_list_is_sound(self):
        lines = (HELPERS / "appstore/nzeus-apps.tsv").read_text(encoding="utf-8").split("\n")
        self.assertEqual(lines[0], "#nzeus-apps 2")
        rows = [l.split("\t") for l in lines[1:] if l]
        url = re.compile(r"^https://github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/releases/download/"
                         r"[A-Za-z0-9_.+-]+/[A-Za-z0-9_.+-]+$")
        seen = {}
        for r in rows:
            with self.subTest(row=r[:2]):
                self.assertIn(len(r), (10, 11), "10 fields, or 11 with parts")
                name, arch, _cat, version, size, link, sha = r[:7]
                self.assertRegex(name, r"^[a-z0-9][a-z0-9+.-]*$")
                self.assertNotIn(name, ("cores", "saves", "roms", "bios"))
                self.assertIn(arch, self.ARCHES)
                self.assertRegex(version, r"^[A-Za-z0-9.+~-]+$")
                self.assertRegex(size, r"^[0-9]+$")
                self.assertRegex(link, url)
                self.assertNotIn("/../", link)
                self.assertRegex(sha, r"^[0-9a-f]{64}$")
                self.assertNotIn((name, arch), seen, "one row per name and processor type")
                seen[(name, arch)] = r
        for (name, arch) in seen:
            with self.subTest(name=name, arch=arch):
                if arch == "all":
                    self.assertFalse([a for (n, a) in seen if n == name and a != "all"],
                                     "an 'all' row and a processor row would both fit one console")
        # an app's parts: each one has a row that fits the same consoles
        for (name, arch), r in seen.items():
            for part in (r[10].split() if len(r) == 11 else []):
                with self.subTest(name=name, arch=arch, part=part):
                    self.assertTrue((part, arch) in seen or (part, "all") in seen,
                                    "a part with no row for this processor type")
        # the HiChip consoles: hedgeg0d's v1.1 release (beta 5's v1.0 set, plus gpSP)
        mipsel = sorted(n for (n, a) in seen if a == "mipsel")
        self.assertEqual(mipsel, sorted(["nzeus-emulators", "nzeus-pcsx", "retro-gambatte", "retro-fceumm",
                                         "retro-gpsp", "retro-snes9x2005", "retro-genesis-plus-gx",
                                         "retro-gwenesis"]))
        self.assertTrue(all("/hedgeg0d/nzeus-emulators/releases/download/v1.1/" in seen[(n, "mipsel")][5]
                            for n in mipsel))


def elf_header(bits64, machine):
    """The first 64 bytes of a little-endian ELF program: class (1 = 32-bit, 2 = 64-bit),
    data (1 = little-endian), version, padding, type (2 = a program), machine."""
    head = b"\x7fELF" + bytes([2 if bits64 else 1, 1, 1]) + b"\0" * 9
    return head + (2).to_bytes(2, "little") + machine.to_bytes(2, "little") + b"\0" * 44


MIPS_ELF = elf_header(False, 8)          # the HiChip consoles (mipsel)
ARM64_ELF = elf_header(True, 183)        # the RK3326 consoles (arm64)
ARM32_ELF = elf_header(False, 40)        # 32-bit ARM (armhf): neither


class NzAppsArch(unittest.TestCase):
    """One download per processor type (nzeus-apps.tsv version 2): the console takes
    the row for its own processor, or an "all" row, and refuses a program made for
    another processor."""
    tearDown = Apps.tearDown
    say_fake = Apps.say_fake
    run_apps = Apps.run_apps
    calls = Apps.calls
    installed = Apps.installed
    leftovers = NzApps.leftovers
    downloads = NzApps.downloads
    publish = NzApps.publish

    URLS = {a: "https://github.com/dev/nzeus-thing/releases/download/v1.0/nzeus-thing-1.0-%s.tar.gz" % a
            for a in ("mipsel", "arm64", "all")}

    def setUp(self):
        NzApps.setUp(self)

    def pin(self, rows, version=2):
        """rows: (arch, release bytes) pairs -> a version 2 list with one row each."""
        lines = ["#nzeus-apps %d" % version]
        for arch, data in rows:
            url = self.URLS[arch]
            (self.fake / "dl" / url.rsplit("/", 1)[1]).write_bytes(data)
            cols = ["nzeus-thing", arch] if version == 2 else ["nzeus-thing"]
            lines.append("\t".join(cols + ["games", "1.0", str(len(data) // 1024 + 1), url,
                                           hashlib.sha256(data).hexdigest(), "dev", "GPL-3.0",
                                           "Test emulator (%s)" % arch]))
        self.nzlist.write_text("\n".join(lines) + "\n", newline="\n")

    def install_as(self, arch):
        self.env["NZ_APPS_ARCH"] = arch
        return self.run_apps("install", "nzeus-thing")

    def fetched(self):
        return [c.rsplit(" ", 1)[1] for c in self.downloads()]

    def test_each_console_takes_its_own_download(self):
        self.pin([("mipsel", make_release(program_data=MIPS_ELF)),
                  ("arm64", make_release(program_data=ARM64_ELF))])
        for arch in ("mipsel", "arm64"):
            with self.subTest(arch=arch):
                (self.fake / "calls").unlink(missing_ok=True)
                result = self.install_as(arch)
                self.assertEqual(result.returncode, 0, result.stdout)
                self.assertEqual(self.fetched(), [self.URLS[arch]])
                self.assertEqual((self.app / "bin/thing").read_bytes()[:20],
                                 (MIPS_ELF if arch == "mipsel" else ARM64_ELF)[:20])
                self.assertIn("INSTALLED nzeus-thing", self.run_apps("status").stdout)
                self.assertEqual(self.run_apps("remove", "nzeus-thing").returncode, 0)

    def test_no_row_for_this_processor_is_not_offered(self):
        self.pin([("mipsel", make_release(program_data=MIPS_ELF))])
        for cmd in ("plan", "install"):
            self.env["NZ_APPS_ARCH"] = "arm64"
            result = self.run_apps(cmd, "nzeus-thing")
            self.assertEqual(result.returncode, 1)
            self.assertIn("not in the App Store list", result.stdout)
        self.assertEqual(self.downloads(), [])

    def test_an_all_row_fits_every_console(self):
        self.pin([("all", make_release())])                  # (a script: no program file)
        for arch in ("mipsel", "arm64"):
            with self.subTest(arch=arch):
                result = self.install_as(arch)
                self.assertEqual(result.returncode, 0, result.stdout)
                self.assertEqual(self.run_apps("remove", "nzeus-thing").returncode, 0)

    def test_two_rows_that_fit_are_a_damaged_list(self):
        self.pin([("arm64", make_release(program_data=ARM64_ELF)), ("all", make_release())])
        result = self.install_as("arm64")
        self.assertEqual(result.returncode, 1)
        self.assertNotIn("DONE", result.stdout)
        self.assertEqual(self.downloads(), [])
        result = self.install_as("mipsel")                    # (only the "all" row fits there)
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_a_version_1_list_is_mipsel_only(self):
        self.pin([("mipsel", make_release(program_data=MIPS_ELF))], version=1)
        result = self.install_as("mipsel")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(self.run_apps("remove", "nzeus-thing").returncode, 0)
        result = self.install_as("arm64")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not in the App Store list", result.stdout)

    def test_an_unknown_list_version_has_no_apps(self):
        self.pin([("mipsel", make_release(program_data=MIPS_ELF))])
        text = self.nzlist.read_text().replace("#nzeus-apps 2", "#nzeus-apps 3", 1)
        self.nzlist.write_text(text, newline="\n")
        result = self.install_as("mipsel")
        self.assertEqual(result.returncode, 1)
        self.assertIn("not in the App Store list", result.stdout)

    def test_a_program_for_another_processor_is_refused(self):
        cases = [("mipsel", ARM64_ELF), ("mipsel", ARM32_ELF), ("arm64", MIPS_ELF), ("arm64", ARM32_ELF),
                 ("arm64", elf_header(True, 183)[:5] + b"\2" + elf_header(True, 183)[6:])]   # (big-endian)
        for arch, program in cases:
            with self.subTest(arch=arch, program=program[:20].hex()):
                self.pin([(arch, make_release(program_data=program))])
                result = self.install_as(arch)
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("made for another kind of console", result.stdout)
                self.assertFalse(self.app.exists())
                self.assertEqual(self.leftovers(), [])
                self.assertEqual(self.installed(), [])

    def test_a_core_library_for_another_processor_is_refused(self):
        core = NZ_MANIFEST.replace("type=player", "type=core").replace("run=bin/thing -iso {file}\n", "")
        good = make_release(manifest=core, program=False, extra=[("thing_libretro.so", "file", ARM64_ELF)])
        bad = make_release(manifest=core, program=False, extra=[("thing_libretro.so", "file", MIPS_ELF)])
        self.pin([("arm64", bad)])
        result = self.install_as("arm64")
        self.assertIn("made for another kind of console", result.stdout)
        self.assertEqual(self.installed(), [])
        self.pin([("arm64", good)])
        result = self.install_as("arm64")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertTrue((self.games / "cores/nzeus-thing/thing_libretro.so").is_file())

    def test_the_processor_comes_from_dpkg(self):
        self.pin([("mipsel", make_release(program_data=MIPS_ELF)),
                  ("arm64", make_release(program_data=ARM64_ELF))])
        del self.env["NZ_APPS_ARCH"]
        self.say_fake("arch.txt", "arm64\n")
        result = self.run_apps("install", "nzeus-thing")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertEqual(self.fetched(), [self.URLS["arm64"]])


if __name__ == "__main__":
    unittest.main(verbosity=2)
