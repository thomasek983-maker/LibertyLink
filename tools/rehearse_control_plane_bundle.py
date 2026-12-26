#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only source QA on a disposable Linux staging tree, never deployment.

Run as an unprivileged operator from a separately reviewed checkout. The exact
commit and archive SHA256 must come from a trusted approval channel, not the
archive itself. An archive's internal manifest is not a signature.
"""
import argparse
import gzip
import hashlib
import hmac
import io
import json
import os
from pathlib import Path
import re
import resource
import shutil
import signal
import stat
import subprocess
import sys
import tarfile
import tempfile
import zlib

PREFIX = "LibertyLink-Control-Plane-QA/"
MAX_COMPRESSED = 32 * 1024 * 1024
MAX_TAR = 36 * 1024 * 1024
MAX_SOURCE = 32 * 1024 * 1024
MAX_FILES = 1024
TEST_TIMEOUT = 150
MAX_LOG = 4 * 1024 * 1024
SOURCE_EXTENSIONS = {".mjs", ".js", ".json", ".md", ".txt", ".go", ".mod", ".py",
                     ".swift", ".cs", ".csproj", ".service", ".patch",
                     ".html", ".css", ".svg", ".ttf"}
TEST_FILES = {
    "community-server/activities.test.mjs", "community-server/domain.test.mjs",
    "community-server/entry.test.mjs", "community-server/properties.test.mjs",
    "community-server/server.test.mjs", "community-server/verify-route-catalog.test.mjs",
    "community-server/recovery.test.mjs",
}
REQUIRED = TEST_FILES | {
    "QA-SOURCE.txt", "SHA256SUMS.txt", "START-HERE.txt", "LICENSE", "VERSION",
    "community-server/server.mjs", "community-server/package.json",
    "community-server/deploy/libertylink-community.service",
    "community-server/deploy/community-ctl.py", "community-server/deploy/check-public.py",
    "community-server/deploy/verify-operator.py", "community-server/deploy/verify-community-backup.mjs",
    "community-server/verify-route-catalog.mjs", "website/community.html",
}
ROOT_FILES = {"QA-SOURCE.txt", "SHA256SUMS.txt", "START-HERE.txt", "LICENSE", "VERSION"}
SPECIAL_SOURCE = {"community-server/.gitignore", "community-server/deploy/Caddyfile"}
SAFE_SEGMENT = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]{0,127}")
PRIVATE_SEGMENTS = {"data", "node_modules", "build", "dist", "bin", "obj",
                    "backups", "backup", "secrets", "private", "credentials",
                    "logs", "diagnostics", "savegames", "saves"}
PRIVATE_LEAF = re.compile(r"(?:^|[-_.])(?:secret|credentials?|passwords?|tokens?|recovery[-_]?key|id_rsa|id_ed25519)(?:[-_.]|$)")


class RehearsalError(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise RehearsalError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def safe_name(name):
    parts = name.split("/")
    if name in ROOT_FILES or name in SPECIAL_SOURCE:
        return True
    if len(parts) < 2 or parts[0] not in {"community-server", "website"}:
        return False
    if any(not SAFE_SEGMENT.fullmatch(part) or part.lower() in PRIVATE_SEGMENTS
           for part in parts):
        return False
    leaf = parts[-1].lower()
    if leaf.startswith(("gtaiv", "playgtaiv", "sgta4")) or PRIVATE_LEAF.search(leaf):
        return False
    return Path(leaf).suffix in SOURCE_EXTENSIONS


def read_regular(archive):
    # No symlink, FIFO, device, inherited fd or unbounded read. A single
    # immutable byte snapshot is what gets hashed and parsed.
    fd = os.open(archive, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as f:
        st = os.fstat(f.fileno())
        require(stat.S_ISREG(st.st_mode) and st.st_size <= MAX_COMPRESSED,
                "archive must be a bounded regular file")
        raw = f.read(MAX_COMPRESSED + 1)
    require(0 < len(raw) <= MAX_COMPRESSED, "invalid compressed archive size")
    return raw


def validate_archive(archive, source_sha, expected_digest):
    require(re.fullmatch(r"[a-f0-9]{40}", source_sha), "expected exact lowercase commit SHA")
    require(re.fullmatch(r"[a-f0-9]{64}", expected_digest), "expected exact lowercase archive SHA256")
    raw = read_regular(archive)
    require(hmac.compare_digest(digest(raw), expected_digest),
            "archive SHA256 does not match independently approved digest")
    with gzip.GzipFile(fileobj=io.BytesIO(raw), mode="rb") as stream:
        unpacked = stream.read(MAX_TAR + 1)
    require(0 < len(unpacked) <= MAX_TAR and len(unpacked) % 512 == 0,
            "invalid or excessive decompressed archive")
    files = {}
    offset = 0
    total = 0
    with tarfile.open(fileobj=io.BytesIO(unpacked), mode="r:") as tar:
        for member in tar:
            name = member.name.removeprefix(PREFIX)
            require(member.name == PREFIX + name and safe_name(name),
                    "unexpected, private or non-source archive path")
            require(member.type == tarfile.REGTYPE and not member.pax_headers and
                    member.offset == offset and member.offset_data == offset + 512 and
                    member.uid == member.gid == member.mtime == 0 and
                    member.mode == 0o644 and member.linkname == "" and
                    member.uname == member.gname == "" and member.devmajor == member.devminor == 0,
                    "unexpected archive metadata, link or special entry")
            require(name not in files and len(files) < MAX_FILES,
                    "duplicate or excessive archive entries")
            require(0 <= member.size <= MAX_SOURCE - total, "source size boundary exceeded")
            offset = member.offset_data + ((member.size + 511) // 512) * 512
            require(offset <= len(unpacked) and not any(unpacked[member.offset_data + member.size:offset]),
                    "unexpected or truncated archive padding")
            total += member.size
            reader = tar.extractfile(member)
            require(reader is not None, "source entry missing bytes")
            content = reader.read()
            require(len(content) == member.size, "truncated source entry")
            files[name] = content
    require(len(unpacked) >= offset + 1024 and not any(unpacked[offset:]),
            "missing end marker or unexpected trailing archive data")
    require(REQUIRED <= files.keys(), "missing required control-plane source or test")
    require(files["QA-SOURCE.txt"] == (source_sha + "\n").encode("ascii"),
            "bundle source marker does not match approved commit")
    # Recompute the exact canonical inventory. Reject omissions, duplicate
    # lines, unknown entries, path tricks, alternate names and stale hashes.
    expected = "".join(digest(files[name]) + "  " + name + "\n"
                       for name in sorted(files) if name != "SHA256SUMS.txt").encode("ascii")
    require(hmac.compare_digest(files["SHA256SUMS.txt"], expected),
            "bundle manifest incomplete, noncanonical or mismatched")
    # Refuse file/directory prefix collisions before extraction.
    for name in files:
        require(not any(parent.as_posix() in files for parent in Path(name).parents),
                "archive file/directory collision")
    return files


def materialize(files, root):
    require(root.is_dir() and not any(root.iterdir()), "staging tree must be empty")
    for name, content in sorted(files.items()):
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("xb") as f:
            f.write(content)


def child_limits():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    resource.setrlimit(resource.RLIMIT_FSIZE, (MAX_LOG, MAX_LOG))


def run_checked(argv, cwd, env, logdir, phase, timeout):
    # No service config, credentials, NODE_OPTIONS, proxy, package manager or
    # user HOME inherited. The reviewed tests bind only ephemeral loopback.
    log = logdir / (phase + ".log")
    with log.open("xb") as out:
        proc = subprocess.Popen(argv, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                stdout=out, stderr=subprocess.STDOUT,
                                start_new_session=True, preexec_fn=child_limits)
        try:
            status = proc.wait(timeout=timeout)
        except (subprocess.TimeoutExpired, KeyboardInterrupt):
            # Abort the entire disposable subprocess group on timeout or
            # operator interruption, including a spawned fixture server.
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait()
            raise RehearsalError(phase + " interrupted or timed out") from None
    require(status == 0, phase + " failed; inspect the reviewed source on a disposable test host")
    require(log.stat().st_size <= MAX_LOG, phase + " output exceeded boundary")
    return log.read_text(encoding="utf-8", errors="strict")


def rehearsal(files, node):
    # Fresh private directory even if the operator's cwd is the live installation.
    # Nothing persists or selects a source tree for installation.
    with tempfile.TemporaryDirectory(prefix="ll-control-qa-", dir="/tmp") as work:
        base = Path(work)
        source, home, scratch, logs = [base / name for name in ("source", "home", "tmp", "logs")]
        for path in (source, home, scratch, logs):
            path.mkdir(mode=0o700)
        materialize(files, source)
        env = {"PATH": str(node.parent) + ":/usr/bin:/bin", "HOME": str(home),
               "TMPDIR": str(scratch), "LANG": "C.UTF-8", "LC_ALL": "C.UTF-8",
               "TZ": "UTC"}
        runtime = run_checked([str(node), "--version"], source, env, logs, "node-version", 10).strip()
        require(re.fullmatch(r"v24\.\d+\.\d+", runtime), "Node.js 24.x required on the target host")
        tests = sorted(str(source / name) for name in files
                       if name.startswith("community-server/") and name.endswith(".test.mjs"))
        report = run_checked([str(node), "--test", "--test-reporter=tap", *tests],
                             source / "community-server", env, logs, "node-suite", TEST_TIMEOUT)
        def count(name):
            matches = re.findall(r"^# " + name + r" (\d+)$", report, re.M)
            require(len(matches) == 1, "missing exact Node test summary")
            return int(matches[0])
        total = count("tests")
        require(total >= len(TEST_FILES) and count("pass") == total and
                all(count(name) == 0 for name in ("fail", "cancelled", "skipped", "todo")),
                "Node suite incomplete or not entirely passing")
        # This reviewed, disposable fixture starts a temporary local service
        # using a newly generated key and database in TMPDIR. Never call the
        # real operator tool against its root-owned default config.
        operator = run_checked([sys.executable, "-I", str(source / "community-server/deploy/verify-operator.py")],
                               source / "community-server", env, logs, "operator-fixture", TEST_TIMEOUT)
        require("PASS local real Node settings, exact directory, closed registration" in operator,
                "operator fixture did not report expected closed-registration verification")
        return {"nodeVersion": runtime, "nodeTestsPassed": total, "disposableOperatorFixture": "passed"}


def execute(archive, source_sha, archive_sha256, node):
    require(sys.platform.startswith("linux") and os.getuid() != 0 and os.geteuid() != 0,
            "run on Linux as a normal unprivileged user, never sudo/root")
    files = validate_archive(archive, source_sha, archive_sha256)
    require(node is not None, "approved Node.js 24 executable not found")
    node = Path(node)
    require(node.is_absolute() and node.is_file() and os.access(node, os.X_OK),
            "Node executable must be an absolute executable path")
    node = node.resolve(strict=True)
    # The disposable operator fixture invokes node by name, so this exact
    # approved executable must also be the first node on its scrubbed PATH.
    require(node.name == "node", "approved Node executable must resolve to a file named node")
    result = rehearsal(files, node)
    return {"status": "source-rehearsal-passed", "sourceSha": source_sha,
            "archiveSha256": archive_sha256, "manifestVerified": True,
            "fileCount": len(files), **result,
            "productionModified": False, "deploymentAuthorized": False,
            "gameplayVerified": False, "publicRegistrationAuthorized": False,
            "operatorReviewRequired": True,
            "remainingOperatorGates": ["review exact live source and service compatibility",
                "verify encrypted backup and achievable rollback, including database compatibility",
                "rehearse restore on isolated disposable state, then explicitly approve upgrade window",
                "retain root-owned configuration and previous source; keep registration and game transport closed",
                "verify actual service health and trusted HTTPS independently after approved upgrade"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--source-sha", required=True)
    parser.add_argument("--archive-sha256", required=True)
    parser.add_argument("--node", default=shutil.which("node"),
                        help="absolute approved Node.js 24 executable (default: current PATH)")
    args = parser.parse_args()
    try:
        result = execute(args.archive, args.source_sha, args.archive_sha256, args.node)
    except (RehearsalError, OSError, EOFError, tarfile.TarError, UnicodeError, subprocess.SubprocessError, zlib.error) as error:
        # Avoid spilling subprocess output, file contents, or sensitive paths.
        detail = str(error) if isinstance(error, RehearsalError) else "unable to validate or run disposable rehearsal"
        print(json.dumps({"status": "source-rehearsal-refused", "reason": detail,
                          "deploymentAuthorized": False, "productionModified": False}), file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
