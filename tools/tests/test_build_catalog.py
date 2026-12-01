#!/usr/bin/env python3
"""Tests for tools/appstore/build_catalog.py (run: python3 tools/tests/test_build_catalog.py)."""
import gzip
import lzma
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "appstore"))

import build_catalog as bc  # noqa: E402
import emulator_results as er  # noqa: E402


def pkg(name, depends="", section="utils", size=100, desc="A test package", version="1.0"):
    """One fake Packages entry."""
    p = {"Package": name, "Section": section, "Installed-Size": str(size),
         "Description": desc, "Version": version}
    if depends:
        p["Depends"] = depends
    return p


def world(*entries):
    """Turn entries into the dict that load_packages returns."""
    return {e["Package"]: e for e in entries}


def run(pk, contents, image=(), versions=None):
    """classify() and return {name: Candidate}."""
    return {c[0]: c for c in bc.classify(pk, contents, set(image), None, versions)}


def with_fields(p, **fields):
    """A package entry with extra fields (Conflicts=..., Breaks=..., Provides=...)."""
    p.update(fields)
    return p


class ClassifyTests(unittest.TestCase):
    def test_keeps_terminal_program(self):
        pk = world(pkg("ninvaders", "libc6, libncurses6", section="games"),
                   pkg("libc6"), pkg("libncurses6", "libc6"))
        got = run(pk, {"ninvaders": {"usr/games/ninvaders"}})
        self.assertIn("ninvaders", got)
        name, kind, cat, size, version, command, summary = got["ninvaders"]
        self.assertEqual((kind, cat, command), ("prog", "games", "ninvaders"))

    def test_drops_direct_gui_dependency(self):
        pk = world(pkg("supertux", "libsdl2-2.0-0", section="games"), pkg("libsdl2-2.0-0"))
        self.assertNotIn("supertux", run(pk, {"supertux": {"usr/games/supertux"}}))

    def test_drops_graphics_library_families(self):
        # found on the console: Atomic Tanks (Allegro 4) printed "Unable to start Allegro"
        for lib in ("liballegro4.4", "python3-pygame", "libgtkmm-3.0-1v5", "libfltk1.1",
                    "libsdl-ttf2.0-0", "libsdl-perl", "libgtk3-perl", "libx11-protocol-perl",
                    "libwxgtk3.2-1", "libglu1-mesa", "libvulkan1", "libdirectfb-1.7-7",
                    "gir1.2-gtk-3.0"):
            pk = world(pkg("game", lib, section="games"), pkg(lib))
            self.assertNotIn("game", run(pk, {"game": {"usr/games/game"}}), lib)

    def test_keeps_lookalike_non_graphics_libraries(self):
        # names that only look graphical: wx's non-screen base, a storage library,
        # a database, an image loader
        for lib in ("libwxbase3.2-1", "libglusterd0", "libtkrzw1", "libgdk-pixbuf-2.0-0"):
            pk = world(pkg("tool", lib), pkg(lib))
            self.assertIn("tool", run(pk, {"tool": {"usr/bin/tool"}}), lib)

    def test_drops_gui_section(self):
        pk = world(pkg("someapp", section="x11"))
        self.assertNotIn("someapp", run(pk, {"someapp": {"usr/bin/someapp"}}))

    def test_keeps_deep_x_library(self):
        pk = world(pkg("mpg123", "libaudio2", section="sound"),
                   pkg("libaudio2", "libxt6"), pkg("libxt6", "libx11-6"), pkg("libx11-6"))
        self.assertIn("mpg123", run(pk, {"mpg123": {"usr/bin/mpg123"}}))

    def test_drops_blocked_by_pin(self):
        pk = world(pkg("i2c-tools", "udev"), pkg("udev"),
                   pkg("alt-ok", "a | udev"), pkg("a"))
        got = run(pk, {"i2c-tools": {"usr/sbin/i2cdetect"}, "alt-ok": {"usr/bin/alt-ok"}})
        self.assertNotIn("i2c-tools", got)
        self.assertIn("alt-ok", got)

    def test_drops_blocked_deep(self):
        pk = world(pkg("tool", "helper"), pkg("helper", "dbus"), pkg("dbus"))
        self.assertNotIn("tool", run(pk, {"tool": {"usr/bin/tool"}}))

    def test_drops_service(self):
        pk = world(pkg("foo"))
        got = run(pk, {"foo": {"usr/sbin/foo", "etc/init.d/foo"}})
        self.assertNotIn("foo", got)

    def test_drops_heavy(self):
        pk = world(pkg("javaprog", "default-jre-headless"), pkg("default-jre-headless"),
                   pkg("bigprog", "bigdata", size=10), pkg("bigdata", size=301 * 1024))
        got = run(pk, {"javaprog": {"usr/bin/javaprog"}, "bigprog": {"usr/bin/bigprog"}})
        self.assertNotIn("javaprog", got)
        self.assertNotIn("bigprog", got)

    def test_drops_missing_dependency(self):
        pk = world(pkg("lonely", "does-not-exist"))
        self.assertNotIn("lonely", run(pk, {"lonely": {"usr/bin/lonely"}}))

    def test_virtual_and_alternatives(self):
        # "mail-transport-agent" is a virtual name provided by a good package
        good = pkg("exim")
        good["Provides"] = "mail-transport-agent (= 1)"
        pk = world(pkg("mailer", "mail-transport-agent"), good)
        self.assertIn("mailer", run(pk, {"mailer": {"usr/bin/mailer"}}))
        # a loop a -> b -> a must not crash
        pk = world(pkg("a", "b"), pkg("b", "a"))
        got = run(pk, {"a": {"usr/bin/a"}, "b": {"usr/bin/b"}})
        self.assertIn("a", got)

    def test_python_library(self):
        pk = world(pkg("python3-serial", "python3", section="python", size=420),
                   pkg("python3"))
        got = run(pk, {"python3-serial": {
            "usr/lib/python3/dist-packages/serial/__init__.py",
            "usr/lib/python3/dist-packages/pyserial-3.5.egg-info/PKG-INFO"}})
        self.assertIn("python3-serial", got)
        c = got["python3-serial"]
        self.assertEqual((c[1], c[2], c[5]), ("lib", "python", "serial"))

    def test_python_library_with_command_is_still_lib(self):
        pk = world(pkg("python3-serial", section="python"))
        got = run(pk, {"python3-serial": {
            "usr/bin/pyserial-miniterm",
            "usr/lib/python3/dist-packages/serial/__init__.py"}})
        c = got["python3-serial"]
        self.assertEqual((c[1], c[2], c[5]), ("lib", "python", "serial"))

    def test_python_library_without_files_is_out(self):
        pk = world(pkg("python3-empty", section="python"))
        self.assertNotIn("python3-empty", run(pk, {}))

    def test_not_apps(self):
        names = ["libfoo1", "foo-dev", "foo-doc", "fonts-bar"]
        pk = world(*[pkg(n) for n in names])
        contents = {n: {"usr/bin/" + n} for n in names}
        self.assertEqual(run(pk, contents), {})

    def test_size_excludes_image_packages(self):
        pk = world(pkg("tool", "libc6, extra", size=10), pkg("libc6", size=3000),
                   pkg("extra", size=5))
        got = run(pk, {"tool": {"usr/bin/tool"}}, image=["libc6"])
        self.assertEqual(got["tool"][3], 15)
        got = run(pk, {"tool": {"usr/bin/tool"}})
        self.assertEqual(got["tool"][3], 3015)

    def test_drops_packages_already_in_the_image(self):
        # apt, bash, login ... are part of the system: never offered, never removable
        pk = world(pkg("htop"), pkg("btop"))
        got = run(pk, {"htop": {"usr/bin/htop"}, "btop": {"usr/bin/btop"}}, image=["htop"])
        self.assertNotIn("htop", got)
        self.assertIn("btop", got)

    def test_drops_programs_that_start_or_switch_off_the_system(self):
        pk = world(pkg("runit-init"), pkg("finit-sysv"), pkg("molly-guard"), pkg("fine"))
        got = run(pk, {"runit-init": {"sbin/halt", "sbin/runit-init"},
                       "finit-sysv": {"usr/sbin/init"},
                       "molly-guard": {"usr/sbin/reboot", "usr/sbin/shutdown"},
                       "fine": {"usr/bin/fine", "usr/bin/initial"}})
        self.assertEqual(sorted(got), ["fine"])

    def test_drops_what_conflicts_with_the_image(self):
        # the console never lets an install remove anything
        pk = world(with_fields(pkg("busybox-static"), Conflicts="busybox"), pkg("busybox"),
                   with_fields(pkg("old-breaker"), Breaks="libc6 (<< 2.30)"),
                   with_fields(pkg("new-breaker"), Breaks="libc6 (<< 2.40)"),
                   with_fields(pkg("old-conflict"), Conflicts="libc6 (<= 2.36-8)"),
                   pkg("libc6", version="2.36-9"))
        contents = {n: {"usr/bin/" + n} for n in ("busybox-static", "old-breaker", "new-breaker", "old-conflict")}
        got = run(pk, contents, image=["busybox", "libc6"], versions={"busybox": "1:1.35.0-4", "libc6": "2.36-9+deb12u14"})
        self.assertEqual(sorted(got), ["old-breaker", "old-conflict"])
        # without the image's versions, any versioned clash counts
        got = run(pk, contents, image=["busybox", "libc6"])
        self.assertEqual(sorted(got), [])

    def test_drops_a_conflict_with_a_name_the_image_provides(self):
        pk = world(with_fields(pkg("inetutils-ping"), Conflicts="ping", Provides="ping"),
                   with_fields(pkg("iputils-ping"), Provides="ping"))
        got = run(pk, {"inetutils-ping": {"bin/ping"}}, image=["iputils-ping"])
        self.assertNotIn("inetutils-ping", got)
        # the usual "Provides: x, Conflicts: x" of a package on its own is fine
        pk = world(with_fields(pkg("mta"), Conflicts="mail-transport-agent", Provides="mail-transport-agent"))
        self.assertIn("mta", run(pk, {"mta": {"usr/sbin/mta"}}))

    def test_drops_what_an_image_package_conflicts_with(self):
        pk = world(pkg("newinit"), with_fields(pkg("sysvinit-core"), Conflicts="newinit, oldtool (<< 2.0)"),
                   pkg("oldtool", version="1.5"))
        got = run(pk, {"newinit": {"usr/bin/newinit"}, "oldtool": {"usr/bin/oldtool"}},
                  image=["sysvinit-core"], versions={"sysvinit-core": "3.06-4"})
        self.assertEqual(sorted(got), [])

    def test_drops_a_conflict_deeper_down(self):
        pk = world(pkg("tool", "helper"), with_fields(pkg("helper"), Conflicts="busybox"), pkg("busybox"))
        self.assertNotIn("tool", run(pk, {"tool": {"usr/bin/tool"}}, image=["busybox"]))
        # ... but a dependency that is already in the image brings nothing new in
        self.assertIn("tool", run(pk, {"tool": {"usr/bin/tool"}}, image=["busybox", "helper"]))

    def test_an_alternative_already_in_the_image_wins(self):
        # like apt: "inetutils-ping | iputils-ping" is met by the image's iputils-ping
        pk = world(pkg("netcheck", "inetutils-ping | iputils-ping", size=10),
                   with_fields(pkg("inetutils-ping", size=500), Conflicts="ping"),
                   with_fields(pkg("iputils-ping", size=300), Provides="ping"))
        got = run(pk, {"netcheck": {"usr/bin/netcheck"}}, image=["iputils-ping"])
        self.assertIn("netcheck", got)
        self.assertEqual(got["netcheck"][3], 10)

    def test_compare_versions_like_dpkg(self):
        cases = [("1.0", "1.0", 0), ("1.0~rc1", "1.0", -1), ("1:0.9", "2.0", 1),
                 ("1.0-1", "1.0-2", -1), ("1.10", "1.9", 1), ("2.36-9+deb12u14", "2.36-9~", 1),
                 ("1.0a", "1.0", 1), ("1.0", "1.0+b1", -1), ("0:1.0", "1.0", 0),
                 ("1.0~~", "1.0~", -1), ("3.6.1", "3.6", 1)]
        for a, b, want in cases:
            with self.subTest(a=a, b=b):
                got = bc.compare_versions(a, b)
                self.assertEqual((got > 0) - (got < 0), want)
        self.assertTrue(bc.version_matches("2.36-9", "<<", "2.40"))
        self.assertFalse(bc.version_matches("2.36-9", ">>", "2.40"))
        self.assertTrue(bc.version_matches("2.36", "<", "2.36"))     # the old "<" means "<="

    def test_relations(self):
        p = {"Conflicts": "a, b (<< 2.0) | c:any, d (>= 1:1.5)", "Breaks": "e"}
        self.assertEqual(bc.relations(p, "Conflicts", "Breaks"),
                         [("a", "", ""), ("b", "<<", "2.0"), ("c", "", ""), ("d", ">=", "1:1.5"), ("e", "", "")])

    def test_command_choice(self):
        pk = world(pkg("alpha"), pkg("beta"))
        got = run(pk, {"alpha": {"usr/bin/zzz", "usr/bin/alpha"},
                       "beta": {"usr/bin/yy", "usr/sbin/aa"}})
        self.assertEqual(got["alpha"][5], "alpha")
        self.assertEqual(got["beta"][5], "aa")

    def test_category_mapping(self):
        self.assertEqual(bc.CATEGORY_OF_SECTION["hamradio"], "electronics")
        self.assertEqual(bc.CATEGORY_OF_SECTION["vcs"], "programming")
        pk = world(pkg("odd", section="weird"), pkg("git", section="vcs"))
        got = run(pk, {"odd": {"usr/bin/odd"}, "git": {"usr/bin/git"}})
        self.assertEqual(got["odd"][2], "tools")
        self.assertEqual(got["git"][2], "programming")
        for cat in bc.CATEGORY_OF_SECTION.values():
            self.assertIn(cat, bc.CATEGORIES)

    def test_deck_part_kept_although_graphical_and_big(self):
        # MPlayer (Media's videos) needs X and GL libraries and is over 300 MB:
        # the rules would drop it, but a Deck app uses it, so it is a "deck" row
        pk = world(pkg("mplayer", "libc6, libx11-6, libgl1", section="video", size=4000),
                   pkg("libc6", size=10000), pkg("libx11-6", size=1000),
                   pkg("libgl1", "libllvm15", size=500), pkg("libllvm15", size=bc.MAX_TOTAL_KB))
        got = run(pk, {"mplayer": {"usr/bin/mplayer"}}, image=["libc6"])
        self.assertEqual(got["mplayer"][:4], ("mplayer", "deck", "media", 4000 + 1000 + 500 + bc.MAX_TOTAL_KB))
        self.assertEqual(got["mplayer"][5], "mplayer")
        self.assertIn("Media", got["mplayer"][6])
        # the hard rules still count: never a part that needs systemd
        pk["mplayer"]["Depends"] = "libc6, systemd"
        pk["systemd"] = pkg("systemd")
        self.assertNotIn("mplayer", run(pk, {"mplayer": {"usr/bin/mplayer"}}, image=["libc6"]))
        # ... and not when it is already part of the system image
        pk["mplayer"]["Depends"] = "libc6"
        self.assertNotIn("mplayer", run(pk, {"mplayer": {"usr/bin/mplayer"}}, image=["libc6", "mplayer"]))


class FileTests(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()

    def path(self, name):
        return os.path.join(self.dir, name)

    def test_load_packages_plain_and_xz(self):
        text = ("Package: foo\nSection: utils\nDepends: bar (>= 1)\nDescription: First line\n"
                " more description\n\nPackage: bar\nSection: libs\n")
        with open(self.path("Packages"), "w", newline="\n") as f:
            f.write(text)
        with lzma.open(self.path("Packages.xz"), "wt", encoding="utf-8") as f:
            f.write(text)
        for name in ("Packages", "Packages.xz"):
            pk = bc.load_packages(self.path(name))
            self.assertEqual(sorted(pk), ["bar", "foo"])
            self.assertEqual(pk["foo"]["Description"], "First line")

    def test_load_contents(self):
        lines = ("FILE LOCATION\n"
                 "usr/games/ninvaders      games/ninvaders\n"
                 "usr/share/doc/x/readme   doc/x\n"
                 "usr/lib/python3/dist-packages/serial/__init__.py  python/python3-serial\n"
                 "etc/init.d/foo           admin/foo,admin/foo-extra\n"
                 "usr/bin/two words        utils/odd\n")
        with gzip.open(self.path("Contents-mipsel.gz"), "wt", encoding="utf-8") as f:
            f.write(lines)
        got = bc.load_contents([self.path("Contents-mipsel.gz")])
        self.assertEqual(got["ninvaders"], {"usr/games/ninvaders"})
        self.assertNotIn("x", got)
        self.assertIn("usr/lib/python3/dist-packages/serial/__init__.py", got["python3-serial"])
        self.assertEqual(got["foo"], {"etc/init.d/foo"})
        self.assertEqual(got["foo-extra"], {"etc/init.d/foo"})

    def test_load_image_packages(self):
        with open(self.path("m.txt"), "w", newline="\n") as f:
            f.write("header\nsuite=bookworm\n\ninstalled packages (name version arch size):\n"
                    "  adduser 3.134 all 686\n  libc6 2.36 mipsel 12000\n\nother section\n")
        self.assertEqual(bc.load_image_packages(self.path("m.txt")), {"adduser", "libc6"})
        self.assertEqual(bc.load_image_versions(self.path("m.txt")), {"adduser": "3.134", "libc6": "2.36"})

    def test_write_catalog_and_tested_merge(self):
        cands = [("zed", "prog", "tools", 5, "1.0", "zed", "Zed\tthe\neditor"),
                 ("ninvaders", "prog", "games", 180, "0.1", "ninvaders", "x" * 100),
                 ("python3-serial", "lib", "python", 420, "3.5", "serial", "Serial")]
        tested = {"ninvaders": {"command": "ninvaders-run", "keys": "A=space",
                                "description": "", "date": "2026-11-28"}}
        out = self.path("catalog.tsv")
        bc.write_catalog(out, cands, tested, "12.15")
        with open(out, "rb") as f:
            raw = f.read()
        self.assertNotIn(b"\r", raw)
        lines = raw.decode("utf-8").split("\n")
        self.assertTrue(lines[0].startswith("#nzeus-appstore 1 built="))
        self.assertTrue(lines[0].endswith(" debian=12.15"))
        self.assertEqual(lines[-1], "")
        rows = [l.split("\t") for l in lines[1:-1]]
        self.assertEqual([r[0] for r in rows], ["ninvaders", "python3-serial", "zed"])
        for r in rows:
            self.assertEqual(len(r), 9)
        n = rows[0]
        self.assertEqual(n[1:8], ["games", "prog", "T", "180", "0.1", "ninvaders-run", "A=space"])
        self.assertEqual(len(n[8]), 60)
        self.assertEqual(rows[1][3], "S")
        self.assertEqual(rows[1][7], "")
        self.assertEqual(rows[2][8], "Zed the editor")

    def test_write_catalog_for_another_processor(self):
        """An arm64 list says so in its first line; programs tried only on the HiChip
        console (hints) keep their command and keys but are not Tested (T) here."""
        cands = [("ninvaders", "prog", "games", 180, "0.1", "ninvaders", "Space"),
                 ("btop", "prog", "tools", 900, "1.2", "btop", "Monitor")]
        tested = {"btop": {"command": "", "keys": "", "description": "", "date": "2026-12-01"}}
        hints = {"ninvaders": {"command": "ninvaders-run", "keys": "A=space",
                               "description": "Invaders", "date": "2026-11-28"}}
        out = self.path("catalog-arm64.tsv")
        bc.write_catalog(out, cands, tested, "12.15", arch="arm64", hints=hints)
        lines = open(out, encoding="utf-8").read().split("\n")
        self.assertTrue(lines[0].endswith(" debian=12.15 arch=arm64"), lines[0])
        rows = {r[0]: r for r in (l.split("\t") for l in lines[1:-1])}
        self.assertEqual(rows["ninvaders"][3:9], ["S", "180", "0.1", "ninvaders-run", "A=space", "Invaders"])
        self.assertEqual(rows["btop"][3], "T")

    def test_arches_know_their_files(self):
        self.assertEqual(bc.ARCHES["mipsel"][0], "catalog.tsv")
        self.assertEqual(bc.ARCHES["arm64"][0], "catalog-arm64.tsv")
        self.assertTrue(os.path.isfile(os.path.join(
            os.path.dirname(bc.__file__), "..", "..", *bc.ARCHES["mipsel"][1].split("/"))))

    def test_load_tested(self):
        with open(self.path("tested.txt"), "w", newline="\n") as f:
            f.write("# comment\n\nninvaders\tninvaders\tA=space\tNice\t2026-11-28\n"
                    "htop\thtop\t\t\t2026-11-29\n")
        t = bc.load_tested(self.path("tested.txt"))
        self.assertEqual(t["ninvaders"]["keys"], "A=space")
        self.assertEqual(t["htop"]["keys"], "")
        self.assertEqual(sorted(t), ["htop", "ninvaders"])

    def test_results_filter(self):
        cands = [("a", "prog", "tools", 1, "1", "a", ""), ("b", "prog", "tools", 1, "1", "b", "")]
        got = bc.apply_results(cands, {"a": "ok", "b": {"result": "fail"}})
        self.assertEqual([c[0] for c in got], ["a"])
        # a Deck part is not a terminal program: kept without an emulator result
        got = bc.apply_results(cands + [("mplayer", "deck", "media", 1, "1", "mplayer", "")], {"a": "ok"})
        self.assertEqual([c[0] for c in got], ["a", "mplayer"])


class ResultsCacheTests(unittest.TestCase):
    """tools/appstore/emulator_results.py: the emulator test's results cache."""

    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.path = os.path.join(self.dir, "emulator-results.json")

    def tearDown(self):
        for n in os.listdir(self.dir):
            os.remove(os.path.join(self.dir, n))
        os.rmdir(self.dir)

    def test_needs_test_new_name(self):
        self.assertTrue(er.needs_test({}, "ninvaders", "0.1"))
        self.assertTrue(er.needs_test({"other": {"result": "ok", "version": "1"}}, "ninvaders", "0.1"))

    def test_needs_test_new_version(self):
        results = {"ninvaders": {"result": "ok", "version": "0.1", "seconds": 3}}
        self.assertTrue(er.needs_test(results, "ninvaders", "0.2"))

    def test_cached_ok_skipped(self):
        results = {"ninvaders": {"result": "ok", "version": "0.1", "seconds": 3}}
        self.assertFalse(er.needs_test(results, "ninvaders", "0.1"))
        # a failure of the same version is cached too
        results["ninvaders"]["result"] = "crash"
        self.assertFalse(er.needs_test(results, "ninvaders", "0.1"))

    def test_record_survives_reload(self):
        self.assertEqual(er.load(self.path), {})  # no file yet
        er.record(self.path, "ninvaders", "0.1", "ok", 12.5)
        er.record(self.path, "cmatrix", "2.0", "crash", 3)
        again = er.load(self.path)
        self.assertEqual(again["ninvaders"], {"result": "ok", "version": "0.1", "seconds": 12.5})
        self.assertEqual(again["cmatrix"]["result"], "crash")
        self.assertFalse(er.needs_test(again, "ninvaders", "0.1"))

    def test_record_replaces_old_version(self):
        er.record(self.path, "ninvaders", "0.1", "install-failed", 1)
        er.record(self.path, "ninvaders", "0.2", "ok", 2)
        self.assertEqual(er.load(self.path)["ninvaders"]["version"], "0.2")

    def test_todo_lists_only_untested(self):
        cat = os.path.join(self.dir, "c.tsv")
        with open(cat, "w", newline="\n") as f:
            f.write("#nzeus-appstore 1 built=2026-11-28 debian=12.15\n"
                    "a\ttools\tprog\tS\t1\t1.0\ta\t\tx\n"
                    "b\ttools\tlib\tS\t1\t2.0\tbmod\t\ty\n")
        er.record(self.path, "a", "1.0", "ok", 1)
        rows = er.todo(cat, er.load(self.path))
        self.assertEqual(rows, [("b", "lib", "bmod", "2.0")])

    def test_bad_results_file_is_an_error(self):
        with open(self.path, "w", newline="\n") as f:
            f.write("{not json")
        with self.assertRaises(ValueError):
            er.load(self.path)


@unittest.skipUnless(sys.platform.startswith("linux"), "emulator_enter.py is Linux only")
class SandboxHelperTests(unittest.TestCase):
    """tools/appstore/emulator_enter.py: the parts that can be checked without root."""

    def setUp(self):
        import emulator_enter
        self.ee = emulator_enter

    def test_filter_jumps_land_inside_the_program(self):
        prog = self.ee.seccomp_program()
        for i, (code, jt, jf, k) in enumerate(prog):
            if code & 0x07 == 0x05:  # a jump
                self.assertLess(i + 1 + max(jt, jf), len(prog))
        self.assertEqual(prog[-1], (0x06, 0, 0, self.ee.RET_KILL_PROCESS))

    def test_filter_checks_the_cpu_first(self):
        prog = self.ee.seccomp_program()
        self.assertEqual(prog[0], (0x20, 0, 0, 4))          # load arch
        self.assertEqual(prog[1][3], self.ee.AUDIT_ARCH_X86_64)

    def test_scrub_removes_setuid_files_and_links(self):
        d = tempfile.mkdtemp()
        try:
            for n in ("good.deb", "evil"):
                open(os.path.join(d, n), "w").close()
            os.chmod(os.path.join(d, "evil"), 0o4755)
            os.symlink("/etc/passwd", os.path.join(d, "link.deb"))
            self.assertEqual(self.ee.scrub(d), 2)
            self.assertEqual(os.listdir(d), ["good.deb"])
        finally:
            for n in os.listdir(d):
                os.remove(os.path.join(d, n))
            os.rmdir(d)


if __name__ == "__main__":
    unittest.main()
