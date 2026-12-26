#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Use a prior local, exact pinned CORE-MATH dependency without fetching it.
The cache is read-only. Only tracked Git archive bytes enter a fresh build.
"""
from pathlib import Path
import hashlib
import os
import plistlib
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile

PIN = "74fcd1094a316164c94481f40f5c9658439bee63"
TREE = "e47f5e260522b7093bfc8346d16fa830ba376118"
RECIPE_SHA256 = "ba997b98a881ff3bc86436d907b6ff29ecf35e1e99edbfdd722a71a4ea31a3b4"
MIN_FREE = 10 * 1024**3
MAX_ARCHIVE_BYTES = 700 * 1024**2
MAX_FILES = 2000


def canonical_dir(path):
    p = Path(path)
    if not p.is_absolute() or p != p.resolve(strict=True) or not p.is_dir():
        raise ValueError("Linked or non-canonical directory")
    return p


def git(source, *args):
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    env["GIT_OPTIONAL_LOCKS"] = "0"
    env["GIT_CONFIG_NOSYSTEM"] = "1"
    env["GIT_CONFIG_GLOBAL"] = os.devnull
    result = subprocess.run(["git", "-c", "core.fsmonitor=false", "-c", "core.untrackedCache=false", "-C", str(source), *args], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True, timeout=60)
    return result.stdout


def exact_files(source, pin=PIN, tree=TREE):
    source = canonical_dir(source)
    canonical_dir(source / ".git")  # Refuse worktree/gitfile redirects.
    if Path(os.fsdecode(git(source, "rev-parse", "--show-toplevel").rstrip(b"\n"))) != source:
        raise ValueError("Unexpected Git worktree")
    if git(source, "rev-parse", "HEAD").strip().decode("ascii") != pin or git(source, "rev-parse", "HEAD^{tree}").strip().decode("ascii") != tree:
        raise ValueError("Wrong dependency commit/tree")
    if git(source, "status", "--porcelain=v1", "--untracked-files=all"):
        raise ValueError("Dependency cache is dirty")
    entries = {}
    for row in git(source, "ls-tree", "-r", "-l", "-z", pin).split(b"\0"):
        if not row:
            continue
        metadata, raw_path = row.split(b"\t", 1)
        mode, kind, oid, size = metadata.split()
        name = os.fsdecode(raw_path)
        if mode not in (b"100644", b"100755") or kind != b"blob" or not re.fullmatch(r"[A-Za-z0-9_./+ -]+", name):
            raise ValueError("Unexpected archive member")
        parts = name.split("/")
        if any(p in ("", ".", "..", ".git") for p in parts) or name in entries:
            raise ValueError("Unsafe archive path")
        entries[name] = (oid.decode("ascii"), int(size), int(mode, 8) & 0o777)
    if not entries or len(entries) > MAX_FILES or sum(e[1] for e in entries.values()) > MAX_ARCHIVE_BYTES:
        raise ValueError("Dependency archive exceeds bounds")
    return entries


def materialize(source, destination, entries, pin=PIN):
    """Stream the pinned archive, verify every blob and write only new files."""
    destination = canonical_dir(destination)
    if any(destination.iterdir()):
        raise ValueError("Archive destination not empty")
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    env.update(GIT_OPTIONAL_LOCKS="0", GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull)
    process = subprocess.Popen(["git", "-C", str(source), "archive", "--format=tar", pin], env=env, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    seen = set()
    try:
        with tarfile.open(fileobj=process.stdout, mode="r|") as archive:
            for member in archive:
                name = member.name.rstrip("/")
                if member.isdir():
                    if not any(path.startswith(name + "/") for path in entries):
                        raise ValueError("Unexpected archive directory")
                    continue
                if not member.isfile() or name not in entries or name in seen:
                    raise ValueError("Unexpected archive member")
                oid, size, mode = entries[name]
                if member.size != size:
                    raise ValueError("Mismatched archive size")
                target = destination.joinpath(*name.split("/"))
                target.parent.mkdir(parents=True, exist_ok=True)
                digest = hashlib.sha1(f"blob {size}\0".encode("ascii"))
                with archive.extractfile(member) as src, target.open("xb") as dst:
                    for chunk in iter(lambda: src.read(65536), b""):
                        digest.update(chunk)
                        dst.write(chunk)
                if digest.hexdigest() != oid or target.stat().st_size != size:
                    raise ValueError("Archive content mismatch")
                target.chmod(mode)
                seen.add(name)
        process.stdout.close()
        if process.wait(timeout=60) != 0 or seen != set(entries):
            raise ValueError("Incomplete dependency archive")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()


def candidates(home, repo):
    root = Path(home) / "Library/Application Support/LibertyLink/builds"
    try:
        root = canonical_dir(root)
    except (ValueError, OSError):
        return
    for build in sorted(root.glob("native.*"), reverse=True):
        if not re.fullmatch(r"native\.[A-Za-z0-9]+", build.name) or build == repo:
            continue
        try:
            source = canonical_dir(build / "out/build/release/_deps/coremath-src")
        except (ValueError, OSError):
            continue
        yield source


def check_space(path):
    if shutil.disk_usage(canonical_dir(path)).free < MIN_FREE:
        raise ValueError("Not enough build space (need at least 10 GiB free before starting). Free space or explicitly choose a dedicated external APFS build folder; no existing builds will be deleted.")


def external_root(path, game, *, expected_uuid=None, expected_inode=None, reserve=True, volume_base=Path("/Volumes")):
    """Select an existing, dedicated, owned external APFS build folder only.
    Test fixtures may inject a temporary volume namespace; CLI cannot.
    Recheck the volume identity before creating a build and before publishing.
    """
    root = canonical_dir(path)
    game = canonical_dir(game)
    volume_base = canonical_dir(volume_base)
    try:
        components = root.relative_to(volume_base).parts
    except ValueError:
        components = ()
    if len(components) < 2 or root == game or root in game.parents or game in root.parents:
        raise ValueError("Choose a dedicated folder on an external APFS volume, separate from the game directory.")
    mount = canonical_dir(volume_base / components[0])
    details = plistlib.loads(subprocess.check_output(["/usr/sbin/diskutil", "info", "-plist", str(mount)], timeout=15))
    uuid = details.get("VolumeUUID", "")
    if not isinstance(uuid, str) or not re.fullmatch(r"[A-Fa-f0-9]{8}(?:-[A-Fa-f0-9]{4}){3}-[A-Fa-f0-9]{12}", uuid):
        raise ValueError("External build volume has no verified UUID.")
    uuid = uuid.upper()
    if (details.get("FilesystemType") != "apfs" or details.get("MountPoint") != str(mount)
            or details.get("Internal") is not False or details.get("WritableVolume") is not True
            or root.stat().st_dev != mount.stat().st_dev):
        raise ValueError("The selected build folder must be on a writable mounted external APFS volume.")
    identity = root.stat()
    inode = str(identity.st_ino)
    if (expected_uuid is not None and uuid != expected_uuid) or (expected_inode is not None and inode != expected_inode):
        raise ValueError("External build volume or selected directory changed; no new native app will be registered.")
    if (identity.st_uid != os.getuid() or not os.access(root, os.W_OK)
            or len(os.fsencode(root)) > 320 or any(ord(c) < 32 or c == ";" for c in str(root))):
        raise ValueError("Choose an owned writable build folder with a normal path (maximum 320 UTF-8 bytes).")
    if reserve:
        check_space(root)
    return str(root), uuid, inode


def prepare(repo):
    repo = canonical_dir(repo)
    recipe = repo / "vendor/x86recomp/cmake/coremath.cmake"
    if recipe.is_symlink() or recipe.resolve(strict=True) != recipe or not recipe.is_file() or hashlib.sha256(recipe.read_bytes()).hexdigest() != RECIPE_SHA256:
        raise ValueError("Unexpected CORE-MATH recipe in pinned runtime")
    check_space(repo)
    for source in candidates(Path.home(), repo):
        try:
            entries = exact_files(source)
        except (ValueError, OSError, subprocess.SubprocessError):
            continue
        if shutil.disk_usage(repo).free < MIN_FREE + sum(e[1] for e in entries.values()):
            raise ValueError("Not enough space for the verified CORE-MATH cache plus 10 GiB build reserve. Use a dedicated external APFS build folder or free space.")
        target = Path(tempfile.mkdtemp(prefix=".libertylink-coremath.", dir=repo))
        try:
            materialize(source, target, entries)
        except (ValueError, OSError, subprocess.SubprocessError, tarfile.TarError):
            shutil.rmtree(target)
            continue
        print("Using a verified, pinned local CORE-MATH source archive (no network fetch).", file=sys.stderr)
        return str(target)
    print("No exact clean CORE-MATH cache found. Trying the normal pinned official upstream; if the host denies access, retry later.", file=sys.stderr)
    return ""


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "external-root":
        root, uuid, inode = external_root(sys.argv[2], sys.argv[3])
        print(root + "\t" + uuid + "\t" + inode)
        return
    if len(sys.argv) == 6 and sys.argv[1] == "external-root-verify":
        external_root(sys.argv[2], sys.argv[3], expected_uuid=sys.argv[4], expected_inode=sys.argv[5], reserve=False)
        return
    if len(sys.argv) != 3 or sys.argv[1] not in ("prepare", "check-space"):
        raise ValueError("Usage: macos-coremath-cache.py prepare|check-space <canonical build directory>")
    if sys.argv[1] == "check-space":
        check_space(sys.argv[2])
    else:
        print(prepare(sys.argv[2]))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
