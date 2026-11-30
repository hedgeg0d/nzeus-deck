#!/usr/bin/env python3
"""The emulator test's results cache (emulator-results.json).

emulator_test.sh asks this file which packages still need testing and writes
each result here as soon as it is known, so a stopped run continues where it
left off. Python 3 standard library only.

File format: {name: {"result": "ok"|"install-failed"|"crash"|"hang"|"missing-lib",
                     "version": "...", "seconds": n}}

Command line (used by emulator_test.sh):
  emulator_results.py todo CATALOG RESULTS            one line per package to test:
                                                      name, kind, command, version
                                                      (separated by a tab)
  emulator_results.py record RESULTS NAME VERSION RESULT SECONDS
  emulator_results.py summary RESULTS                 counts per result
"""
import collections
import json
import os
import sys
import tempfile

try:
    import fcntl  # Linux: lets several workers write at the same time safely
except ImportError:  # Windows: only the unit tests run there, one writer
    fcntl = None

TAB = chr(9)
NL = chr(10)

RESULT_NAMES = ("ok", "install-failed", "crash", "hang", "missing-lib")


def load(path):
    """Read the results file. A missing file is an empty cache; a damaged file
    is an error (better to stop than to start a many-hour run from nothing)."""
    if not os.path.exists(path):
        return {}
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    if not text.strip():
        return {}
    try:
        data = json.loads(text)
    except ValueError as e:
        raise ValueError("results file %s is damaged: %s" % (path, e))
    if not isinstance(data, dict):
        raise ValueError("results file %s is not a dictionary" % path)
    return data


def needs_test(results, name, version):
    """True if this package (at this version) has no result yet.
    A cached failure of the same version is not tested again."""
    old = results.get(name)
    if not isinstance(old, dict):
        return True
    return old.get("version") != version


def record(path, name, version, result, seconds):
    """Add or replace one package's result and save the file.
    Safe with several workers: a lock file serialises the read-change-write,
    and the file is replaced in one step so a power cut never leaves half a file."""
    lock = open(path + ".lock", "a")
    try:
        if fcntl:
            fcntl.flock(lock, fcntl.LOCK_EX)
        data = load(path)
        data[name] = {"result": result, "version": version, "seconds": seconds}
        folder = os.path.dirname(os.path.abspath(path))
        fd, tmp = tempfile.mkstemp(dir=folder, prefix=".results-")
        with os.fdopen(fd, "w", encoding="utf-8", newline=NL) as f:
            json.dump(data, f, indent=1, sort_keys=True)
            f.write(NL)
        os.replace(tmp, path)
    finally:
        lock.close()  # closing also releases the lock


def read_catalog(path):
    """Read a catalog.tsv into a list of (name, kind, command, version)."""
    rows = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.rstrip(NL)
            if not line or line.startswith("#"):
                continue
            c = line.split(TAB) + [""] * 9
            # columns: name category kind label size_kb version command keys summary
            rows.append((c[0], c[2], c[6], c[5]))
    return rows


def todo(catalog_path, results):
    """The catalog rows that still need testing."""
    return [r for r in read_catalog(catalog_path) if needs_test(results, r[0], r[3])]


def main(argv):
    if len(argv) >= 4 and argv[1] == "todo":
        for row in todo(argv[2], load(argv[3])):
            print(TAB.join(row))
    elif len(argv) == 7 and argv[1] == "record":
        record(argv[2], argv[3], argv[4], argv[5], float(argv[6]))
    elif len(argv) == 3 and argv[1] == "summary":
        counts = collections.Counter(v.get("result") for v in load(argv[2]).values())
        for key in sorted(counts, key=str):
            print("%-16s %6d" % (key, counts[key]))
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
