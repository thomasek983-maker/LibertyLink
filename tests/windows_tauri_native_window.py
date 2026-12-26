#!/usr/bin/env python3
"""Verify and extract only the frozen internal Windows QA portable artifact."""
import hashlib
from pathlib import Path, PurePosixPath
import re
import stat
import sys
import zipfile

SOURCE = "5210ae58bb4a28b375cdc1d7325b825700cdeb38"
OUTER_SHA = "c5785286411f5b9b5bb8767a82881663335ea933cb87e7d7a9bc702e29cc6db3"
PORTABLE = "LibertyLink-Windows-LAN-QA.zip"


def hash_file(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def index(z):
    result = {}
    size = 0
    for entry in z.infolist():
        p = PurePosixPath(entry.filename)
        if (not p.parts or p.is_absolute() or any(x in ("..", ".") for x in p.parts)
                or "\\" in entry.filename or ":" in entry.filename
                or stat.S_ISLNK(entry.external_attr >> 16) or entry.flag_bits & 1):
            raise ValueError("Unsafe archive entry")
        if entry.is_dir():
            continue
        key = p.as_posix().casefold()
        size += entry.file_size
        if key in result or size > 512 * 1024 * 1024 or len(result) >= 10000:
            raise ValueError("Duplicate entry or excessive archive expansion")
        if p.name.casefold() in {"gtaiv.exe", "playgtaiv.exe", "gtaiv", "id_rsa", ".env"} or p.name.casefold().startswith("sgta4"):
            raise ValueError("Unexpected game, save or credential")
        result[key] = entry
    return result


def extract(outer, dest):
    if hash_file(outer) != OUTER_SHA:
        raise ValueError("Frozen outer artifact digest mismatch")
    if dest.exists():
        raise ValueError("Destination must be fresh")
    dest.mkdir()
    with zipfile.ZipFile(outer) as z:
        files = index(z)
        if set(files) != {PORTABLE.casefold(), "libertylink-setup.exe", "sha256sums.txt"}:
            raise ValueError("Unexpected exact artifact contents")
        sums = z.read(files["sha256sums.txt"]).decode("ascii")
        match = re.search(r"(?m)^([0-9a-f]{64})  " + re.escape(PORTABLE) + r"\r?$", sums)
        if not match:
            raise ValueError("Portable archive missing digest")
        archive = dest / PORTABLE
        with archive.open("xb") as out, z.open(files[PORTABLE.casefold()]) as stream:
            import shutil
            shutil.copyfileobj(stream, out)
        if hash_file(archive) != match[1]:
            raise ValueError("Portable archive digest mismatch")
    app = dest / "portable"
    app.mkdir()
    with zipfile.ZipFile(archive) as z:
        files = index(z)
        if z.read(files["qa-source.txt"]).decode("ascii").strip() != SOURCE:
            raise ValueError("Wrong exact packaged source")
        for entry in files.values():
            z.extract(entry, app)
    dashboard = app / "LibertyLink-Dashboard.exe"
    print(f"Frozen packaged source {SOURCE}; dashboard SHA256 {hash_file(dashboard)}; archive SHA256 {hash_file(archive)}")


if __name__ == "__main__":
    extract(Path(sys.argv[1]), Path(sys.argv[2]))
