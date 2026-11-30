#!/usr/bin/env python3
"""Pack the placeholder Games app into a release file, the way docs/GAMES-APPS.md
describes, and print the row for core/deck-modern/appstore/nzeus-apps.tsv
(list version 2: the 2nd column is the processor type, here "all").

  python3 tools/appstore/games-placeholder/make_release.py OUTDIR [RELEASE_URL]

The file is the same byte for byte every time (fixed dates and owners), so its
SHA-256 doesn't change unless a file does. RELEASE_URL is where it will be on
GitHub (https://github.com/OWNER/REPO/releases/download/TAG/FILE); without it the
row says so and must not be added to the list.
"""
import hashlib
import io
import os
import sys
import tarfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
FILES = [  # (name in the archive, where it comes from, mode)
    ("nzeus-app.txt", os.path.join(HERE, "nzeus-app.txt"), 0o644),
    ("nzeus-games", os.path.join(HERE, "nzeus-games"), 0o755),
    ("README.txt", os.path.join(HERE, "README.txt"), 0o644),
    ("LICENSE.txt", os.path.join(REPO, "LICENSE"), 0o644),
]


def manifest_value(key):
    for line in open(os.path.join(HERE, "nzeus-app.txt"), encoding="utf-8"):
        if line.startswith(key + "="):
            return line.split("=", 1)[1].strip()
    return ""


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    url = sys.argv[2] if len(sys.argv) > 2 else ""
    name, version = manifest_value("name"), manifest_value("version")
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.GNU_FORMAT) as tar:
        for arcname, path, mode in FILES:
            data = open(path, "rb").read().replace(b"\r\n", b"\n")   # (never Windows line ends)
            info = tarfile.TarInfo(arcname)
            info.size, info.mode, info.mtime = len(data), mode, 1795942800
            info.uid = info.gid = 0
            info.uname = info.gname = "root"
            tar.addfile(info, io.BytesIO(data))
    import gzip
    packed = io.BytesIO()
    with gzip.GzipFile(fileobj=packed, mode="wb", mtime=0) as gz:   # (no date in the header)
        gz.write(raw.getvalue())
    data = packed.getvalue()
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, f"{name}-{version}.tar.gz")
    open(path, "wb").write(data)
    sha = hashlib.sha256(data).hexdigest()
    # (its program is a shell script, so one download fits every console: arch "all")
    row = "\t".join([name, "all", "games", version, str(len(data) // 1024 + 1), url or "(the GitHub release address)",
                     sha, "NZEUS (placeholder)", "GPL-3.0", "Placeholder Games app (shows the Games tile works)"])
    print(path)
    print(f"{len(data)} bytes, sha256 {sha}")
    print("row for nzeus-apps.tsv:" if url else "row (add the address first):")
    print(row)


if __name__ == "__main__":
    main()
