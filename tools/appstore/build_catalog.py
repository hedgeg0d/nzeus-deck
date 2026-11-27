#!/usr/bin/env python3
"""Build the NZEUS Deck App Store list (catalog.tsv) from Debian's own package files.

Run on a PC (WSL or Linux), Python 3 standard library only:

  build_catalog.py --lists DIR --out catalog.tsv [--results emulator-results.json]

DIR holds Packages.xz, Contents-mipsel.gz and Contents-all.gz (bookworm main, mipsel).

This file does the FILTER part: which Debian packages could run on the Deck.
  1. keep programs (a command in a bin folder) and Python libraries (python3-*)
  2. drop what needs a desktop screen, systemd/udev/dbus, a background service,
     missing dependencies, or something very heavy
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

# Package names that are not programs people open.
NOT_APPS = re.compile(r"(^lib|-dev$|-doc$|-dbg$|-dbgsym$|^fonts-|-data$|-common$)")
NOT_PY_LIBS = re.compile(r"(-dev$|-doc$|-dbg$|-dbgsym$)")

SUMMARY_MAX = 60

# One catalog entry: (name, kind, category, size_kb, version, command, summary)
# kind is "prog" (a program you open) or "lib" (a Python library).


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


def load_image_packages(path):
    """Package names already installed in the NZEUS system image (from its manifest)."""
    names = set()
    in_list = False
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("installed packages"):
                in_list = True
                continue
            if in_list:
                if line.startswith("  ") and line.strip():
                    names.add(line.split()[0])
                elif line.strip() == "":
                    break
    return names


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

def classify(pk, contents, image_pkgs, stats=None):
    """Decide which packages go in the store. Returns a list of
    (name, kind, category, size_kb, version, command, summary).
    If stats is a Counter, it is filled with how many packages each rule removed."""
    if stats is None:
        stats = collections.Counter()
    provides = build_provides(pk)
    memo = {}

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
            if all(a in GUI_LIBS for a in alts):
                return True
        return False

    def closure(n):
        """Everything installing n pulls in (the first fine option of each clause)."""
        seen, todo = set(), [n]
        while todo:
            x = todo.pop()
            if x in seen:
                continue
            if x not in pk:  # virtual name: use its first fine provider
                fine = [q for q in sorted(provides.get(x, ())) if blocked(q) is None]
                if fine:
                    todo.append(fine[0])
                continue
            seen.add(x)
            for alts in dependency_clauses(pk[x]):
                fine = [a for a in alts if blocked(a) is None]
                if fine:
                    todo.append(fine[0])
        return seen

    result = []
    for name in sorted(pk):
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
    return result


def apply_results(entries, results):
    """Keep only entries whose emulator-test result is ok.
    results maps name -> "ok" or name -> {"result": "ok", ...}."""
    kept = []
    for e in entries:
        r = results.get(e[0])
        if isinstance(r, dict):
            r = r.get("result")
        if r == "ok":
            kept.append(e)
    return kept


# ---------------------------------------------------------------- writing

def clean(text, limit=None):
    """One field of a catalog line: no tab or newline inside, optionally cut short."""
    text = re.sub(r"[\t\r\n]+", " ", str(text)).strip()
    return text[:limit] if limit else text


def write_catalog(path, entries, tested, debian_date, built=None):
    """Write catalog.tsv. Tested programs get label T and use the command, keys and
    (if given) description from tested.txt; all others get label S."""
    built = built or datetime.date.today().isoformat()
    lines = ["#nzeus-appstore 1 built=%s debian=%s" % (built, clean(debian_date))]
    for name, kind, category, size_kb, version, command, summary in sorted(entries):
        label, keys = "S", ""
        t = tested.get(name)
        if t:
            label = "T"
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
    ap.add_argument("--lists", required=True,
                    help="folder with Packages.xz, Contents-mipsel.gz, Contents-all.gz")
    ap.add_argument("--out", required=True, help="catalog.tsv to write")
    ap.add_argument("--results", help="emulator-results.json; only names with result ok are kept")
    ap.add_argument("--manifest", default=os.path.join(
        root, "ports", "r36s-hichip", "rootfs", "debian", "manifest",
        "debian-rootfs-manifest.txt"), help="package list of the system image")
    ap.add_argument("--tested", default=os.path.join(here, "tested.txt"))
    ap.add_argument("--debian", default="12.15", help="Debian point release for the header")
    ap.add_argument("--counts", help="write the per-rule counts to this file")
    args = ap.parse_args()

    pk = load_packages(os.path.join(args.lists, "Packages.xz"))
    contents = load_contents([os.path.join(args.lists, "Contents-mipsel.gz"),
                              os.path.join(args.lists, "Contents-all.gz")])
    image = load_image_packages(args.manifest)
    stats = collections.Counter()
    entries = classify(pk, contents, image, stats)
    if args.results:
        with open(args.results, "r", encoding="utf-8") as f:
            entries = apply_results(entries, json.load(f))
    write_catalog(args.out, entries, load_tested(args.tested), args.debian)

    print("packages in Packages.xz:", len(pk))
    for key in sorted(stats):
        print("  %-48s %6d" % (key, stats[key]))
    print("written:", len(entries), "->", args.out)
    if args.counts:
        write_counts(args.counts, stats, [
            "App Store filter counts (loose screen rule, Debian 12 bookworm main mipsel)",
            "packages in Packages.xz: %d" % len(pk),
            "image packages (not counted in size): %d" % len(image),
            "written to catalog: %d" % len(entries), ""])


if __name__ == "__main__":
    main()
