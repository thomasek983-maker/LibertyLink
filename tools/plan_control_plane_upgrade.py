#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Plan or simulate a CLOSED Community control-plane *source* upgrade.

Default mode is read-only archive validation and a plan. --simulate creates
only an anonymous private /tmp fixture. There is intentionally no option to
choose a live root, database, environment file, service, or activation mode.
A valid archive and successful simulation never authorize a deployment.
"""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import sqlite3
import stat
import sys
import tempfile

# Read-only planning should not create bytecode beside the trusted operator tool.
sys.dont_write_bytecode = True
import rehearse_control_plane_bundle as qa

FAILURES = ("backup", "candidate", "post-swap", "health")
CLOSED_ENV = b"LL_ENABLE_REGISTRATION=0\nLL_TRUST_LOCAL_PROXY=1\n"


class GateFailure(RuntimeError):
    """A bounded fixture gate failed; no secret or live details."""


def require(condition, message):
    if not condition:
        raise GateFailure(message)


def inventory(root):
    """Inspect only the simulator's internally created private source tree."""
    require(root.is_dir() and not root.is_symlink(), "source fixture is not a real directory")
    files = {}
    for parent, dirs, names in os.walk(root, followlinks=False):
        for name in dirs:
            path = Path(parent) / name
            require(stat.S_ISDIR(path.lstat().st_mode) and not path.is_symlink(),
                    "unexpected directory link in source fixture")
        for name in names:
            path = Path(parent) / name
            mode = path.lstat().st_mode
            require(stat.S_ISREG(mode) and path.stat().st_nlink == 1,
                    "unexpected linked/special source fixture file")
            files[path.relative_to(root).as_posix()] = (path.read_bytes(), stat.S_IMODE(mode))
    return files


def source_bytes(snapshot):
    return {name: content for name, (content, _) in snapshot.items()}


def inventory_digest(snapshot):
    # Include names, modes, lengths, and every byte; no source content enters
    # the result. The SHA is evidence about this fixture only.
    encoded = json.dumps([(name, mode, len(content), hashlib.sha256(content).hexdigest())
                          for name, (content, mode) in sorted(snapshot.items())],
                         separators=(",", ":")).encode()
    return hashlib.sha256(encoded).hexdigest()


def sqlite_rows(path):
    # Immutable fixture rows, never user data. Mode ro refuses a missing DB.
    connection = sqlite3.connect(path.as_uri() + "?mode=ro", uri=True)
    try:
        return connection.execute("PRAGMA quick_check").fetchall(), connection.execute(
            "SELECT registration_open,gameplay_enabled,marker FROM fixture_state").fetchall()
    finally:
        connection.close()


def sqlite_backup(src, dest):
    first = sqlite3.connect(src.as_uri() + "?mode=ro", uri=True)
    second = sqlite3.connect(dest)
    try:
        first.backup(second)
    finally:
        second.close()
        first.close()


class DisposableLayout:
    """Own both source directories and synthetic state; paths never accepted."""
    def __init__(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="ll-closed-upgrade-", dir="/tmp")
        self.root = Path(self.tmp.name)
        self.swapped = False
        self.exchange_count = 0

    def __enter__(self):
        try:
            self.active = self.root / "active-source"
            self.candidate = self.root / "staged-source"
            self.private = self.root / "outside-source"
            for path in (self.active, self.candidate, self.private):
                path.mkdir(mode=0o700)
            # An explicit synthetic old layout; NOT the actual VPS version.
            qa.materialize({
                "community-server/server.mjs": b"// synthetic previous source\n",
                "website/index.html": b"<!-- synthetic previous site -->\n",
                "VERSION": b"fixture-previous\n",
            }, self.active)
            self.env = self.private / "community.env"
            self.env.write_bytes(CLOSED_ENV)
            self.env.chmod(0o600)
            self.db = self.private / "fixture.sqlite"
            connection = sqlite3.connect(self.db)
            try:
                connection.execute("CREATE TABLE fixture_state(registration_open INTEGER,"
                                   "gameplay_enabled INTEGER,marker TEXT)")
                connection.execute("INSERT INTO fixture_state VALUES (0,0,'synthetic-no-accounts')")
                connection.commit()
            finally:
                connection.close()
            self.db.chmod(0o600)
            self.backup = self.private / "fixture-backup.sqlite"
            return self
        except BaseException:
            self.tmp.cleanup()
            raise

    def __exit__(self, *_):
        self.tmp.cleanup()

    def private_snapshot(self):
        return self.env.read_bytes(), self.db.read_bytes()

    def closed(self):
        return (self.env.read_bytes() == CLOSED_ENV and
                sqlite_rows(self.db) == ([("ok",)], [(0, 0, "synthetic-no-accounts")]))

    def exchange(self):
        """One Linux renameat2(RENAME_EXCHANGE), anchored to our own dirfd."""
        # No fallback two-rename gap. A missing syscall/filesystem capability
        # refuses the simulation instead of silently trying another operation.
        fd = os.open(self.root, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
        try:
            both = [os.stat(name, dir_fd=fd, follow_symlinks=False)
                    for name in ("active-source", "staged-source")]
            require(all(stat.S_ISDIR(item.st_mode) for item in both) and
                    both[0].st_dev == both[1].st_dev == os.fstat(fd).st_dev,
                    "atomic source directories must share the private filesystem")
            libc = ctypes.CDLL(None, use_errno=True)
            syscall = getattr(libc, "renameat2", None)
            require(syscall is not None, "Linux renameat2 unavailable")
            syscall.argtypes = (ctypes.c_int, ctypes.c_char_p, ctypes.c_int,
                                ctypes.c_char_p, ctypes.c_uint)
            syscall.restype = ctypes.c_int
            require(syscall(fd, b"active-source", fd, b"staged-source", 2) == 0,
                    "atomic directory exchange unavailable or refused")
            # Record the exchange before fsync so a later error still rolls back.
            self.swapped = not self.swapped
            self.exchange_count += 1
            os.fsync(fd)
        finally:
            os.close(fd)


def plan(source_sha, archive_sha256, files):
    return {
        "status": "closed-upgrade-plan",
        "sourceSha": source_sha, "archiveSha256": archive_sha256,
        "manifestVerified": True, "fileCount": len(files),
        "deploymentAuthorized": False, "liveUpgradeSupported": False,
        "productionModified": False, "liveHealthVerified": False,
        "publicRegistrationAuthorized": False, "gameplayVerified": False,
        "operatorGates": [
            "independent trusted source and archive approval; actual source-only rehearsal on the VPS",
            "owner-approved maintenance window; close registration and keep Entry/game transport disabled",
            "review actual root-owned source-only layout and unit; same-filesystem candidate and previous source",
            "verified encrypted off-host backup and isolated restore; separately confirm database migration/rollback compatibility",
            "stop ingress and service; verify no SQLite writer; preserve original state/sidecars and private config as separate rollback set",
            "manual separately-reviewed root staging and atomic source exchange; preserve previous source",
            "restart only closed service; verify local health/registration/directory plus independent trusted HTTPS",
            "on failed or uncertain check stop ingress/service, never blindly swap; identify source/state, then restore approved rollback",
        ],
        "runbook": "community-server/deploy/CLOSED-SOURCE-UPGRADE.md",
    }


def simulate(files, node, fail_at=None):
    """Use only private synthetic source/state. Real QA uses throwaway tests."""
    require(fail_at is None or fail_at in FAILURES, "unexpected failure injection")
    with DisposableLayout() as layout:
        before = inventory(layout.active)
        private_before = layout.private_snapshot()
        require(layout.closed(), "synthetic previous state not closed")
        qa.materialize(files, layout.candidate)
        original_digest = inventory_digest(before)
        gate = "backup"
        backup_verified = False
        staged_verified = False
        qa_result = None
        reason = None
        try:
            sqlite_backup(layout.db, layout.backup)
            layout.backup.chmod(0o600)
            if fail_at == "backup":
                layout.backup.write_bytes(b"deliberate synthetic corrupted backup")
            try:
                backup_verified = sqlite_rows(layout.backup) == sqlite_rows(layout.db)
            except sqlite3.DatabaseError:
                backup_verified = False
            require(backup_verified, "synthetic backup verification refused")

            gate = "candidate"
            if fail_at == "candidate":
                # Deliberately modify a disposable source file, never live.
                (layout.candidate / "VERSION").write_bytes(b"synthetic corrupt candidate")
            staged = inventory(layout.candidate)
            staged_verified = source_bytes(staged) == files
            require(staged_verified, "installed candidate does not match exact approved bytes")
            gate = "source-QA"
            qa_result = qa.rehearsal(files, node)
            require(layout.closed() and layout.private_snapshot() == private_before,
                    "private fixture changed before exchange")

            gate = "exchange"
            layout.exchange()
            # Both directories now have exchanged names in one syscall.
            require(inventory(layout.active) == staged and inventory(layout.candidate) == before,
                    "source exchange did not retain exact previous bytes")
            if fail_at == "post-swap":
                raise GateFailure("synthetic interruption after source exchange")
            gate = "closed-health"
            # This is a simulated service gate, NOT the real VPS health.
            # qa.rehearsal already proved actual disposable Node/operator QA.
            # Simulate a damaged post-swap candidate (or a failed service).
            if fail_at == "health":
                (layout.active / "VERSION").write_bytes(b"synthetic post-swap damage")
            require(inventory(layout.active) == staged and layout.closed() and
                    layout.private_snapshot() == private_before,
                    "synthetic closed health refused")
        except BaseException:
            # Even an unexpected interruption after the successful kernel
            # exchange must attempt the reverse exchange before reporting.
            # Any rollback syscall/fsync failure aborts without a success claim.
            reason = gate
            if layout.swapped:
                layout.exchange()
                require(inventory(layout.active) == before, "synthetic rollback did not restore previous bytes")
                require(layout.private_snapshot() == private_before and layout.closed(),
                        "synthetic rollback changed private state")
        # Check final state again, even for failures before the first exchange.
        previous_preserved = inventory(layout.candidate if layout.swapped else layout.active) == before
        private_unchanged = layout.private_snapshot() == private_before and layout.closed()
        require(previous_preserved and private_unchanged, "synthetic preservation invariant failed")
        require(reason is None or not layout.swapped, "synthetic failed exchange was not rolled back")
        return {
            "status": "simulation-passed" if reason is None else "simulation-refused",
            "failedGate": reason, "injectedFailure": fail_at,
            "syntheticBackupVerified": backup_verified,
            "stagedBytesVerified": staged_verified, "sourceQA": qa_result,
            "atomicExchangeCount": layout.exchange_count,
            "rollbackPerformed": reason is not None and layout.exchange_count == 2,
            "previousSourcePreserved": previous_preserved,
            "previousSourceDigest": original_digest,
            "activeSourceDigest": inventory_digest(inventory(layout.active)),
            "syntheticPrivateStateUnchanged": private_unchanged,
            "simulatedClosedHealth": reason is None,
            "syntheticOnly": True, "liveHealthVerified": False,
            "productionModified": False, "deploymentAuthorized": False,
            "publicRegistrationAuthorized": False, "gameplayVerified": False,
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--source-sha", required=True)
    parser.add_argument("--archive-sha256", required=True)
    parser.add_argument("--simulate", action="store_true", help="run only a private disposable source exchange")
    parser.add_argument("--fail-at", choices=FAILURES, help="simulation only: inject a failing gate")
    parser.add_argument("--node", default=shutil.which("node"), help="approved Node 24 executable for simulation")
    args = parser.parse_args()
    try:
        require(sys.platform.startswith("linux") and os.getuid() != 0 and os.geteuid() != 0,
                "Linux normal user required; never sudo/root")
        require(args.fail_at is None or args.simulate, "--fail-at requires --simulate")
        files = qa.validate_archive(args.archive, args.source_sha, args.archive_sha256)
        result = plan(args.source_sha, args.archive_sha256, files)
        if args.simulate:
            require(args.node is not None, "approved Node executable missing")
            node = Path(args.node)
            require(node.is_absolute() and node.is_file() and os.access(node, os.X_OK),
                    "approved absolute executable Node path required")
            node = node.resolve(strict=True)
            require(node.name == "node", "approved Node executable must resolve to a file named node")
            result.update(simulate(files, node, args.fail_at))
        print(json.dumps(result, indent=2))
        return 2 if result["status"] == "simulation-refused" else 0
    except (GateFailure, qa.RehearsalError, OSError, ValueError, EOFError,
            qa.tarfile.TarError, qa.zlib.error, sqlite3.DatabaseError):
        print(json.dumps({"status": "closed-upgrade-refused", "deploymentAuthorized": False,
                          "productionModified": False, "liveUpgradeSupported": False}), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
