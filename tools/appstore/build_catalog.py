#!/usr/bin/env python3
"""Build the NZEUS Deck App Store list (catalog.tsv) from Debian's own package files.

Run on a PC (WSL or Linux), Python 3 standard library only:

  build_catalog.py --lists DIR --out catalog.tsv [--results emulator-results.json]
  build_catalog.py --arch arm64 --manifest MANIFEST --lists DIR --out catalog-arm64.tsv ...

DIR holds Packages.xz, Contents-ARCH.gz and Contents-all.gz (bookworm main, for
one processor type: mipsel for the HiChip consoles, the default; arm64 for the
RK3326 ones). The list is for that processor type only: its first line says
"arch=ARCH", and the Deck refuses a list made for another one.

This file does the FILTER part: which Debian packages could run on the Deck.
  1. keep programs (a command in a bin folder) and Python libraries (python3-*)
  2. drop what is already part of the system image, what would take over
     starting or switching off the console (halt, reboot, init ...), what needs a
     desktop screen, systemd/udev/dbus, a background service, missing
     dependencies or something very heavy, and what can only be installed by
     removing a part of the system image (Conflicts / Breaks): the console never
     lets an install remove anything
  3. write one tab-separated line per package
"""
import argparse
import collections
import datetime
import gzip
import json
import lzma
import os
import re
import sys

sys.setrecursionlimit(20000)  # dependency chains can be long

# ---------------------------------------------------------------- the rules

# The store's categories, in the order of the category list on screen.
CATEGORIES = ["games", "tools", "internet", "programming", "python",
              "electronics", "science", "media"]

# Debian section -> store category. Any section not listed goes to "tools".
CATEGORY_OF_SECTION = {}
for _cat, _sections in [
    ("games", "games"),
    ("tools", "utils admin misc text shells editors otherosfs"),
    ("internet", "net web mail comm news httpd"),
    ("programming", "devel vcs interpreters golang ruby perl php haskell ocaml "
                    "lisp rust javascript"),
    ("python", "python"),
    ("electronics", "electronics hamradio"),
    ("science", "science math"),
    ("media", "sound video graphics"),
]:
    for _s in _sections.split():
        CATEGORY_OF_SECTION[_s] = _cat

# A program is "graphical" only if IT directly depends on one of these
# (the loose rule: X libraries pulled in deeper down only cost card space).
GUI_LIBS = {
    "libx11-6", "libwayland-client0", "libwayland-server0", "libgtk-3-0",
    "libgtk2.0-0", "libgtk-4-1", "libqt5gui5", "libqt6gui6", "libqt5core5a",
    "libqt6core6", "libsdl2-2.0-0", "libgl1", "libegl1", "libgles2", "libglx0",
    "libopengl0", "xserver-xorg-core", "libsdl1.2debian", "libxcb1",
    "libfltk1.3", "libwxgtk3.2-1", "libglut3.12", "libglfw3", "liballegro5.2",
    "libsfml-graphics2.5", "libfox-1.6-0", "libxaw7", "libxt6", "libxext6",
    "libxft2", "libx11-xcb1", "tk8.6", "python3-tk", "libtk8.6", "python3-gi",
    "libqt5widgets5", "libqt6widgets6",
}
# ... and whole families of graphics libraries, by the start of the name (the
# exact list above missed Allegro 4, pygame, gtkmm and others: Atomic Tanks got
# in and said "Unable to start Allegro" on the console).
GUI_PREFIX = re.compile(
    r"^(liballegro|libsdl|python3-pygame|libgtk|gir1\.2-gtk|libqt|libx11|libxcb"
    r"|libgl[0-9x]|libglu[0-9]|libegl|libgles|libopengl|libglew|libglut|freeglut|libglfw"
    r"|libvulkan|libwayland|libsfml|libcsfml|libclutter|libfltk|libwxgtk|libxaw|libxt6"
    r"|libxext|libxft|libxmu|libxpm|libxrender|libxrandr|libxi6|libxinerama|libxcursor"
    r"|libxxf86|libxss|libsvga|libdirectfb|libggi|libtk8|tk8|python3-tk|python3-pyqt"
    r"|python3-wx|libsmpeg|libguichan|libcegui|libogre|libirrlicht|libclanlib|libplib"
    r"|libosg|libraylib)")
GUI_SECTIONS = {"x11", "gnome", "kde", "xfce"}

# The Deck has no systemd, so a program that needs one of these (anywhere down
# its dependencies, with no other way to satisfy it) can never work.
BLOCKED = {"systemd", "systemd-sysv", "udev", "dbus", "dbus-daemon",
           "dbus-system-bus-common", "libpam-systemd"}

# Anything that pulls in one of these is too heavy for the card.
HEAVY = {"default-jre-headless", "openjdk-17-jre-headless", "nodejs",
         "mono-runtime", "ghc", "gnat", "julia", "mariadb-server-core",
         "postgresql-15", "erlang-base", "r-base-core", "texlive-base"}
MAX_TOTAL_KB = 300 * 1024  # 300 MB with everything it pulls in

# Commands that start, stop or switch off the whole system. A package that brings
# one of these (runit-init, finit-sysv, molly-guard ...) would replace the
# console's own; the store never offers it.
SYSTEM_COMMANDS = {"halt", "reboot", "poweroff", "shutdown", "init", "telinit"}

# Package names that are not programs people open.
NOT_APPS = re.compile(r"(^lib|-dev$|-doc$|-dbg$|-dbgsym$|^fonts-|-data$|-common$)")
NOT_PY_LIBS = re.compile(r"(-dev$|-doc$|-dbg$|-dbgsym$)")

SUMMARY_MAX = 60

# The processor types there is a console for, and the files each one uses:
#   list name in core/deck-modern/appstore/, the system image's package manifest
#   (relative to the repository), the "tried on a real console" file in this folder
ARCHES = {
    "mipsel": ("catalog.tsv",
               "ports/r36s-hichip/rootfs/debian/manifest/debian-rootfs-manifest.txt",
               "tested.txt"),
    "arm64": ("catalog-arm64.tsv",
              "ports/r36s-rk3326/rootfs/debian/manifest/debian-rootfs-manifest.txt",
              "tested-arm64.txt"),
}

# Parts of NZEUS Deck's own apps that the store installs on first use: in the
# list even though the rules below would leave them out (they need the screen,
# they are big), because a Deck app uses them, not the owner directly. Kind
# "deck" in the list: no Home tile; opening one opens its app.
#   name -> (category, summary)
DECK_PARTS = {
    # Media > Videos plays videos full screen with MPlayer (core/deck-modern/nzeus-video)
    "mplayer": ("media", "Video player for Media: plays your videos full screen"),
}

# One catalog entry: (name, kind, category, size_kb, version, command, summary)
# kind is "prog" (a program you open), "lib" (a Python library) or "deck"
# (a part of a Deck app, DECK_PARTS).


# ---------------------------------------------------------------- reading files

def open_text(path):
    """Open a plain, .gz or .xz file as text."""
    if path.endswith(".xz"):
        return lzma.open(path, "rt", encoding="utf-8", errors="replace")
    if path.endswith(".gz"):
        return gzip.open(path, "rt", encoding="utf-8", errors="replace")
    return open(path, "r", encoding="utf-8", errors="replace")


def load_packages(path):
    """Read a Debian Packages file into {package name: {field: value}}.
    Only the first line of each field is kept (that is all we need)."""
    pk = {}
    cur = {}
    with open_text(path) as f:
        for line in f:
            if line.strip() == "":  # a blank line ends one package
                if "Package" in cur:
                    pk[cur["Package"]] = cur
                cur = {}
                continue
            if line[0] in " \t":  # continuation of the previous field
                continue
            key, _, value = line.partition(":")
            cur[key] = value.strip()
    if "Package" in cur:
        pk[cur["Package"]] = cur
    return pk


# Files we care about in the Contents lists.
PROG_PATH = re.compile(r"^(usr/)?(bin|games|sbin)/[^/]+$")
PYLIB_PATH = re.compile(r"^usr/lib/python3/dist-packages/.+")
INITD_PATH = re.compile(r"^etc/init\.d/[^/]+$")


def load_contents(paths):
    """Read Contents files into {package name: set of its files}.
    Only files under bin/ games/ sbin/ (also with usr/ in front), the Python
    dist-packages folder and etc/init.d/ (a background service) are kept."""
    out = collections.defaultdict(set)
    for path in paths:
        with open_text(path) as f:
            for line in f:
                parts = line.rstrip("\n").rsplit(None, 1)
                if len(parts) != 2:
                    continue
                file_path, owners = parts[0].strip(), parts[1]
                if not (PROG_PATH.match(file_path) or PYLIB_PATH.match(file_path)
                        or INITD_PATH.match(file_path)):
                    continue
                for owner in owners.split(","):
                    out[owner.split("/")[-1]].add(file_path)
    return dict(out)


def load_image_versions(path):
    """{package name: version} for the packages already installed in the NZEUS
    system image (from its manifest: "  name version arch size")."""
    versions = {}
    in_list = False
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("installed packages"):
                in_list = True
                continue
            if in_list:
                if line.startswith("  ") and line.strip():
                    cols = line.split()
                    versions[cols[0]] = cols[1] if len(cols) > 1 else ""
                elif line.strip() == "":
                    break
    return versions


def load_image_packages(path):
    """Package names already installed in the NZEUS system image (from its manifest)."""
    return set(load_image_versions(path))


def load_tested(path):
    """Read tested.txt: name<TAB>command<TAB>keys<TAB>description<TAB>date.
    Lines starting with # and empty lines are skipped."""
    tested = {}
    if not os.path.exists(path):
        return tested
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line.strip() or line.startswith("#"):
                continue
            cols = line.split("\t") + [""] * 5
            tested[cols[0]] = {"command": cols[1], "keys": cols[2],
                               "description": cols[3], "date": cols[4]}
    return tested


# ---------------------------------------------------------------- versions

def _order(c):
    """dpkg's sort order of one character of a version ("" = the end)."""
    if c == "" or c.isdigit():
        return 0
    if c.isalpha():
        return ord(c)
    if c == "~":
        return -1  # "~" sorts before everything, even the end: 1.0~rc1 < 1.0
    return ord(c) + 256


def _compare_part(a, b):
    """Compare two version parts the way dpkg does (letters, then numbers, in turns)."""
    i = j = 0
    while i < len(a) or j < len(b):
        # the non-digit run
        while (i < len(a) and not a[i].isdigit()) or (j < len(b) and not b[j].isdigit()):
            ac = _order(a[i] if i < len(a) else "")
            bc = _order(b[j] if j < len(b) else "")
            if ac != bc:
                return ac - bc
            i += 1
            j += 1
        # the number run (as numbers: 10 > 9)
        while i < len(a) and a[i] == "0":
            i += 1
        while j < len(b) and b[j] == "0":
            j += 1
        first_diff = 0
        while i < len(a) and a[i].isdigit() and j < len(b) and b[j].isdigit():
            if not first_diff:
                first_diff = ord(a[i]) - ord(b[j])
            i += 1
            j += 1
        if i < len(a) and a[i].isdigit():
            return 1
        if j < len(b) and b[j].isdigit():
            return -1
        if first_diff:
            return first_diff
    return 0


def compare_versions(a, b):
    """Below 0 if version a is older than b, 0 if the same, above 0 if newer."""
    def split(v):
        epoch, _, rest = v.rpartition(":") if ":" in v else ("0", "", v)
        upstream, _, revision = rest.rpartition("-") if "-" in rest else (rest, "", "")
        return int(epoch or 0), upstream, revision
    ea, ua, ra = split(a)
    eb, ub, rb = split(b)
    if ea != eb:
        return ea - eb
    return _compare_part(ua, ub) or _compare_part(ra, rb)


def version_matches(version, op, wanted):
    """Does `version` satisfy "(op wanted)", e.g. ("1.2", "<<", "2.0") -> True."""
    c = compare_versions(version, wanted)
    return {"<<": c < 0, "<": c <= 0, "<=": c <= 0, "=": c == 0,
            ">=": c >= 0, ">": c >= 0, ">>": c > 0}.get(op, True)


def relations(p, *fields):
    """[(name, op, version)] from relation fields such as Conflicts: "a, b (<< 2.0)".
    op and version are "" when no version is given."""
    out = []
    for field in fields:
        for clause in p.get(field, "").split(","):
            for alt in clause.split("|"):
                alt = alt.strip()
                if not alt:
                    continue
                name = re.split(r"[ (:\[]", alt)[0]
                m = re.search(r"\(\s*(<<|<=|=|>=|>>|<|>)\s*([^)\s]+)\s*\)", alt)
                out.append((name, m.group(1), m.group(2)) if m else (name, "", ""))
    return out


# ---------------------------------------------------------------- dependencies

def dependency_clauses(p):
    """The dependencies of a package as a list of clauses; each clause is a list of
    alternative names (a | b means either one will do)."""
    clauses = []
    for field in ("Pre-Depends", "Depends"):
        for clause in p.get(field, "").split(","):
            clause = clause.strip()
            if not clause:
                continue
            # cut the version and architecture off each name: "libc6 (>= 2.3)", "perl:any"
            alts = [re.split(r"[ (:\[]", a.strip())[0] for a in clause.split("|")]
            clauses.append(alts)
    return clauses


def build_provides(pk):
    """{virtual name: set of packages that provide it}."""
    provides = collections.defaultdict(set)
    for name, p in pk.items():
        for item in p.get("Provides", "").split(","):
            item = item.strip().split(" ")[0]
            if item:
                provides[item].add(name)
    return provides


def size_kb_of(p):
    try:
        return int(p.get("Installed-Size", "0") or 0)
    except ValueError:
        return 0


def pick_command(files):
    """Command names found in a package's bin folders (sorted A-Z, no repeats)."""
    names = {f.rsplit("/", 1)[-1] for f in files if PROG_PATH.match(f)}
    return sorted(names)


def pick_module(name, files):
    """Top-level Python module names in a package's dist-packages files."""
    mods = set()
    prefix = "usr/lib/python3/dist-packages/"
    for f in files:
        if not f.startswith(prefix):
            continue
        top = f[len(prefix):].split("/")[0]
        if top == "__pycache__" or top.endswith((".egg-info", ".dist-info", ".pth")):
            continue
        if top.endswith(".py"):
            top = top[:-3]
        elif "." in top:  # e.g. foo.cpython-311-mips-linux-gnu.so
            top = top.split(".")[0]
        if top.isidentifier():
            mods.add(top)
    return sorted(mods)


# ---------------------------------------------------------------- the filter

def classify(pk, contents, image_pkgs, stats=None, image_versions=None):
    """Decide which packages go in the store. Returns a list of
    (name, kind, category, size_kb, version, command, summary).
    If stats is a Counter, it is filled with how many packages each rule removed.
    image_versions ({name: version} of the system image) lets a versioned
    Conflicts/Breaks be checked exactly; without it, any version counts."""
    if stats is None:
        stats = collections.Counter()
    image_versions = image_versions or {}
    provides = build_provides(pk)
    memo = {}

    # what the image's own packages conflict with or break: {name: [(op, version)]}
    image_against = collections.defaultdict(list)
    for p in image_pkgs:
        if p in pk:
            for t, op, ver in relations(pk[p], "Conflicts", "Breaks"):
                if t != p:
                    image_against[t].append((op, ver))
    # the virtual names the image's packages provide
    image_provides = set()
    for p in image_pkgs:
        if p in pk:
            for item in pk[p].get("Provides", "").split(","):
                item = item.strip().split(" ")[0]
                if item:
                    image_provides.add(item)

    def hits_image(t, op, ver, x):
        """Would "x Conflicts/Breaks t (op ver)" need a package of the image removed?"""
        if t == x:
            return False
        if t in image_pkgs:
            have = image_versions.get(t)
            return not op or not have or version_matches(have, op, ver)
        return not op and t in image_provides  # (an unversioned clash with a virtual name)

    def conflicts_with_image(pulled):
        """True if installing these packages would remove a part of the system image."""
        for x in pulled:
            if x in image_pkgs:  # already there: nothing new comes in
                continue
            for t, op, ver in relations(pk[x], "Conflicts", "Breaks"):
                if hits_image(t, op, ver, x):
                    return True
            # the other way round: an image package that conflicts with x
            names = [(x, pk[x].get("Version", ""))]
            for item in pk[x].get("Provides", "").split(","):
                item = item.strip().split(" ")[0]
                if item:
                    names.append((item, ""))
            for n, have in names:
                for op, ver in image_against.get(n, ()):
                    if not op or (have and version_matches(have, op, ver)):
                        return True
        return False

    def blocked(n, stack=()):
        """None = can be installed here, else the reason ("blocked" or "missing")."""
        if n in memo:
            return memo[n]
        if n in BLOCKED:
            return "blocked"
        if n in stack:  # a loop: a name being judged counts as fine
            return None
        if n not in pk:  # maybe a virtual name; fine if some provider is fine
            prov = provides.get(n)
            if not prov:
                memo[n] = "missing"
                return "missing"
            reasons = [blocked(q, stack + (n,)) for q in sorted(prov)]
            memo[n] = None if None in reasons else reasons[0]
            return memo[n]
        for alts in dependency_clauses(pk[n]):  # every clause needs one fine option
            reasons = [blocked(a, stack + (n,)) for a in alts]
            if None not in reasons:
                memo[n] = reasons[0]
                return reasons[0]
        memo[n] = None
        return None

    def needs_screen(n):
        """True if the package itself directly needs a desktop toolkit/X/GL."""
        if pk[n].get("Section", "").split("/")[-1] in GUI_SECTIONS:
            return True
        for alts in dependency_clauses(pk[n]):
            if all(a in GUI_LIBS or GUI_PREFIX.match(a) for a in alts):
                return True
        return False

    def closure(n):
        """Everything installing n pulls in (the first fine option of each clause;
        like apt, an option that is already in the system image wins)."""
        seen, todo = set(), [n]
        while todo:
            x = todo.pop()
            if x in seen:
                continue
            if x not in pk:  # virtual name: an image package that provides it, else the first fine one
                fine = [q for q in sorted(provides.get(x, ())) if blocked(q) is None]
                have = [q for q in fine if q in image_pkgs]
                if have or fine:
                    todo.append((have or fine)[0])
                continue
            seen.add(x)
            for alts in dependency_clauses(pk[x]):
                fine = [a for a in alts if blocked(a) is None]
                have = [a for a in fine if a in image_pkgs or a in image_provides]
                if have or fine:
                    todo.append((have or fine)[0])
        return seen

    result = []
    for name in sorted(pk):
        if name in DECK_PARTS:  # (their own rules: after this loop)
            continue
        files = contents.get(name, set())
        commands = pick_command(files)
        # A python3-* package with a module under dist-packages is a library,
        # even if it also ships a command. Otherwise a bin command makes it a program.
        if (name.startswith("python3-") and not NOT_PY_LIBS.search(name)
                and pick_module(name, files)):
            kind = "lib"
        elif commands and not NOT_APPS.search(name):
            kind = "prog"
        else:
            continue
        stats["candidates " + kind] += 1

        if name in image_pkgs:
            stats["out: already in the system image (" + kind + ")"] += 1
            continue
        if SYSTEM_COMMANDS & set(commands):
            stats["out: starts or switches off the system (" + kind + ")"] += 1
            continue
        if needs_screen(name):
            stats["out: needs a desktop screen (" + kind + ")"] += 1
            continue
        reason = blocked(name)
        if reason:
            stats["out: " + reason + " (" + kind + ")"] += 1
            continue
        stats["pass loose rule " + kind] += 1
        if any(INITD_PATH.match(f) for f in files):
            stats["out: background service (" + kind + ")"] += 1
            continue
        pulled = closure(name)
        if pulled & HEAVY:
            stats["out: heavy runtime (" + kind + ")"] += 1
            continue
        if sum(size_kb_of(pk[x]) for x in pulled) > MAX_TOTAL_KB:
            stats["out: over 300 MB (" + kind + ")"] += 1
            continue
        if conflicts_with_image(pulled):
            stats["out: would remove a part of the system (" + kind + ")"] += 1
            continue

        # size shown in the store: what is not already in the system image
        size_kb = sum(size_kb_of(pk[x]) for x in pulled if x not in image_pkgs)
        if kind == "prog":
            command = name if name in commands else commands[0]
            category = CATEGORY_OF_SECTION.get(
                pk[name].get("Section", "").split("/")[-1], "tools")
        else:
            mods = pick_module(name, files)
            wanted = name[len("python3-"):]
            command = ""
            for guess in (wanted, wanted.replace("-", "_")):
                if guess in mods:
                    command = guess
                    break
            command = command or mods[0]
            category = "python"
        stats["final " + kind] += 1
        result.append((name, kind, category, size_kb, pk[name].get("Version", ""),
                       command, pk[name].get("Description", "")))

    # The Deck's own parts: only the hard rules count - the package must be
    # there, installable here (nothing blocked or missing) and must never
    # remove a part of the system image.
    for name, (category, summary) in sorted(DECK_PARTS.items()):
        if name not in pk or name in image_pkgs:
            continue
        if blocked(name) or conflicts_with_image(closure(name)):
            stats["out: deck part can't be installed"] += 1
            continue
        size_kb = sum(size_kb_of(pk[x]) for x in closure(name) if x not in image_pkgs)
        stats["final deck"] += 1
        result.append((name, "deck", category, size_kb, pk[name].get("Version", ""), name, summary))
    return result


def apply_results(entries, results):
    """Keep only entries whose emulator-test result is ok (and the Deck's own
    parts: they are not terminal programs, the emulator test can't run them).
    results maps name -> "ok" or name -> {"result": "ok", ...}."""
    kept = []
    for e in entries:
        r = results.get(e[0])
        if isinstance(r, dict):
            r = r.get("result")
        if r == "ok" or e[1] == "deck":
            kept.append(e)
    return kept


# ---------------------------------------------------------------- writing

def clean(text, limit=None):
    """One field of a catalog line: no tab or newline inside, optionally cut short."""
    text = re.sub(r"[\t\r\n]+", " ", str(text)).strip()
    return text[:limit] if limit else text


def write_catalog(path, entries, tested, debian_date, built=None, arch=None, hints=None):
    """Write catalog.tsv. Tested programs get label T and use the command, keys and
    (if given) description from tested.txt; all others get label S.
    arch (mipsel, arm64): the processor type the list is for, written into the
    first line. hints: the same columns as tested, tried on ANOTHER processor type:
    their command, keys and description are used, but they don't get label T
    (Tested means tried on a console of this list's type)."""
    built = built or datetime.date.today().isoformat()
    head = "#nzeus-appstore 1 built=%s debian=%s" % (built, clean(debian_date))
    if arch:
        head += " arch=%s" % clean(arch)
    lines = [head]
    for name, kind, category, size_kb, version, command, summary in sorted(entries):
        label, keys = "S", ""
        t = tested.get(name)
        if t:
            label = "T"
        else:
            t = (hints or {}).get(name)
        if t:
            command = t["command"] or command
            keys = t["keys"]
            summary = t["description"] or summary
        row = [clean(name), category, kind, label, str(size_kb), clean(version),
               clean(command), clean(keys), clean(summary, SUMMARY_MAX)]
        lines.append("\t".join(row))
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def write_counts(path, stats, extra_lines=()):
    """Write the per-rule counts as a plain text report."""
    lines = list(extra_lines)
    for key in sorted(stats):
        lines.append("%-48s %6d" % (key, stats[key]))
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


# ---------------------------------------------------------------- command line

def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.normpath(os.path.join(here, "..", ".."))
    ap = argparse.ArgumentParser(description="Build the App Store catalog.tsv")
    ap.add_argument("--arch", default="mipsel", choices=sorted(ARCHES),
                    help="processor type of the consoles the list is for (default mipsel)")
    ap.add_argument("--lists", required=True,
                    help="folder with Packages.xz, Contents-ARCH.gz, Contents-all.gz")
    ap.add_argument("--out", required=True, help="catalog.tsv to write")
    ap.add_argument("--results", help="emulator-results.json; only names with result ok are kept")
    ap.add_argument("--manifest", help="package list of the system image (default: the "
                    "manifest of the port with this processor type)")
    ap.add_argument("--tested", help="programs tried on a console of this processor type "
                    "(default: tested.txt for mipsel, tested-ARCH.txt otherwise)")
    ap.add_argument("--debian", default="12.15", help="Debian point release for the header")
    ap.add_argument("--counts", help="write the per-rule counts to this file")
    args = ap.parse_args()
    _, manifest_rel, tested_name = ARCHES[args.arch]
    manifest = args.manifest or os.path.join(root, *manifest_rel.split("/"))
    if not os.path.isfile(manifest):
        sys.exit("no system image manifest %s (give --manifest)" % manifest)
    tested_path = args.tested or os.path.join(here, tested_name)
    # programs tried on the HiChip console: their commands and keys are good on
    # any console, but they are not "Tested" on another processor type
    hints = load_tested(os.path.join(here, "tested.txt")) if args.arch != "mipsel" else None

    pk = load_packages(os.path.join(args.lists, "Packages.xz"))
    arches = {p.get("Architecture") for p in pk.values()} - {"all", None}
    if arches and arches != {args.arch}:
        sys.exit("%s is for %s, not %s" % (os.path.join(args.lists, "Packages.xz"),
                                           " ".join(sorted(arches)), args.arch))
    contents = load_contents([os.path.join(args.lists, "Contents-%s.gz" % args.arch),
                              os.path.join(args.lists, "Contents-all.gz")])
    image_versions = load_image_versions(manifest)
    image = set(image_versions)
    stats = collections.Counter()
    entries = classify(pk, contents, image, stats, image_versions)
    if args.results:
        with open(args.results, "r", encoding="utf-8") as f:
            before = len(entries)
            entries = apply_results(entries, json.load(f))
            stats["out: not ok in the emulator test (or not tested)"] = before - len(entries)
    write_catalog(args.out, entries, load_tested(tested_path), args.debian,
                  arch=args.arch, hints=hints)

    print("packages in Packages.xz:", len(pk))
    for key in sorted(stats):
        print("  %-48s %6d" % (key, stats[key]))
    print("written:", len(entries), "->", args.out)
    if args.counts:
        write_counts(args.counts, stats, [
            "App Store filter counts (loose screen rule, Debian 12 bookworm main %s)" % args.arch,
            "packages in Packages.xz: %d" % len(pk),
            "image packages (not counted in size): %d" % len(image),
            "written to catalog: %d" % len(entries), ""])


if __name__ == "__main__":
    main()
