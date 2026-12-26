#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Structural refusal tests and actual disposable QA bundle rehearsal.

Run from repository root with Python >=3.10 and Node 24. The full integration
builds from exact HEAD (tracked source only) and needs an unprivileged Linux
user and ephemeral loopback sockets for the reviewed Node tests.
"""
import gzip
import hashlib
import io
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest import mock

import build_control_plane_bundle as builder
import rehearse_control_plane_bundle as qa

SHA = "a" * 40


def manifest(files):
    return "".join(qa.digest(files[name]) + "  " + name + "\n"
                   for name in sorted(files) if name != "SHA256SUMS.txt").encode()


def sample():
    files = {name: b"test content\n" for name in qa.REQUIRED}
    files["QA-SOURCE.txt"] = (SHA + "\n").encode()
    files["SHA256SUMS.txt"] = manifest(files)
    return files


def archive_bytes(files, extra=None, trailing=b""):
    # Exact builder metadata, with explicitly selected corrupt cases.
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w:", format=tarfile.PAX_FORMAT) as archive:
        for name, content in sorted(files.items()):
            info = tarfile.TarInfo(qa.PREFIX + name)
            info.size = len(content)
            info.mode = 0o644
            archive.addfile(info, io.BytesIO(content))
        if extra:
            info, content = extra
            archive.addfile(info, io.BytesIO(content))
    return gzip.compress(out.getvalue() + trailing, mtime=0)


class ArchiveValidationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = Path(self.temp.name) / "fixture.tar.gz"

    def write(self, data):
        self.path.write_bytes(data)
        return qa.digest(data)

    def refused(self, files=None, *, extra=None, trailing=b""):
        sha = self.write(archive_bytes(files if files is not None else sample(), extra, trailing))
        with self.assertRaises(qa.RehearsalError):
            qa.validate_archive(self.path, SHA, sha)

    def test_exact_manifest(self):
        expected = sample()
        digest = self.write(archive_bytes(expected))
        self.assertEqual(qa.validate_archive(self.path, SHA, digest), expected)

    def test_digest_and_commit(self):
        digest = self.write(archive_bytes(sample()))
        for sha, checksum in (("b" * 40, digest), (SHA, "0" * 64), ("main", digest), (SHA, "sha256")):
            with self.subTest(sha=sha, checksum=checksum), self.assertRaises(qa.RehearsalError):
                qa.validate_archive(self.path, sha, checksum)

    def test_private_game_and_traversal(self):
        for name in ("community-server/.env", "community-server/data/notes.txt",
                     "community-server/recovery-key.txt", "community-server/player.sqlite",
                     "community-server/../private.txt", "/absolute.txt",
                     "website/fonts/gtaiv.exe", "website/GTAIV.txt",
                     "website/player/sgta400.txt", "website/credentials.json",
                     "website/unsafe\\path.txt", "website//bad.txt", "docs/readme.md",
                     "community-server/foreign.sh", "community-server/server.mjs/inside.txt"):
            with self.subTest(path=name):
                files = sample()
                files[name] = b"new file"
                files["SHA256SUMS.txt"] = manifest(files)
                self.refused(files)

    def test_missing_duplicate_and_bad_manifest(self):
        for corrupt in (lambda f: f.pop("community-server/server.mjs"),
                        lambda f: f.pop("community-server/domain.test.mjs"),
                        lambda f: f.update({"SHA256SUMS.txt": b"invalid\n"}),
                        lambda f: f.update({"SHA256SUMS.txt": f["SHA256SUMS.txt"] + f["SHA256SUMS.txt"]}),
                        lambda f: f.update({"VERSION": b"changed"})):
            files = sample()
            corrupt(files)
            self.refused(files)
        duplicate = tarfile.TarInfo(qa.PREFIX + "VERSION")
        duplicate.mode = 0o644
        duplicate.size = 1
        self.refused(extra=(duplicate, b"x"))

    def test_symlink_hardlink_special_and_trailing(self):
        for kind in (tarfile.SYMTYPE, tarfile.LNKTYPE, tarfile.DIRTYPE, tarfile.FIFOTYPE,
                     tarfile.CHRTYPE, tarfile.BLKTYPE):
            with self.subTest(kind=kind):
                link = tarfile.TarInfo(qa.PREFIX + "website/safe.txt")
                link.mode = 0o644
                link.type = kind
                link.linkname = "VERSION"
                self.refused(extra=(link, b""))
        self.refused(trailing=b"x" + b"\0" * 511)

    def test_hidden_nonzero_member_padding_refused(self):
        raw = bytearray(gzip.decompress(archive_bytes(sample())))
        with tarfile.open(fileobj=io.BytesIO(raw), mode="r:") as tar:
            member = next(iter(tar))
        self.assertNotEqual(member.size % 512, 0)
        raw[member.offset_data + member.size] = 1
        digest = self.write(gzip.compress(raw, mtime=0))
        with self.assertRaises(qa.RehearsalError):
            qa.validate_archive(self.path, SHA, digest)

    def test_linked_archive_refused_without_following(self):
        checksum = self.write(archive_bytes(sample()))
        link = self.path.with_suffix(".link")
        link.symlink_to(self.path)
        with self.assertRaises(OSError):
            qa.validate_archive(link, SHA, checksum)

    def test_decompression_limit(self):
        data = archive_bytes(sample())
        digest = self.write(data)
        with mock.patch.object(qa, "MAX_TAR", 1024), self.assertRaises(qa.RehearsalError):
            qa.validate_archive(self.path, SHA, digest)

    def test_mismatch_never_executes_source(self):
        self.write(archive_bytes(sample()))
        with mock.patch.object(qa, "rehearsal") as runner, self.assertRaises(qa.RehearsalError):
            qa.execute(self.path, SHA, "0" * 64, sys.executable)
        runner.assert_not_called()


@unittest.skipUnless(sys.platform.startswith("linux") and os.geteuid() != 0 and shutil.which("node"),
                     "requires Linux normal user and Node executable")
class ActualBundleRehearsal(unittest.TestCase):
    def test_exact_HEAD_bundle_and_credential_isolation(self):
        sha = subprocess.check_output(["git", "rev-parse", "HEAD^{commit}"], cwd=builder.ROOT,
                                      text=True).strip()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            archive = root / "source.tar.gz"
            builder.build(sha, archive)
            checksum = hashlib.sha256(archive.read_bytes()).hexdigest()
            live = root / "simulated-live.sqlite"
            live.write_bytes(b"do not modify this simulated live database")
            sentinel = live.read_bytes()
            # Untrusted parent configuration must not leak into the staging
            # subprocesses. In particular, the operator fixture uses a fresh
            # TMPDIR database even when these values exist in the parent.
            env = {"LL_COMMUNITY_DATABASE": str(live), "LL_COMMUNITY_ADMIN_KEY": "not-a-real-key",
                   "LL_ENABLE_REGISTRATION": "1", "NODE_OPTIONS": "--invalid-node-option",
                   "HTTP_PROXY": "http://127.0.0.1:1",
                   "HOME": str(root / "untrusted-home"), "TMPDIR": str(root)}
            with mock.patch.dict(os.environ, env):
                result = qa.execute(archive, sha, checksum, shutil.which("node"))
            self.assertEqual(live.read_bytes(), sentinel)
            self.assertEqual(result["sourceSha"], sha)
            self.assertEqual(result["archiveSha256"], checksum)
            self.assertGreaterEqual(result["nodeTestsPassed"], len(qa.TEST_FILES))
            self.assertEqual(result["disposableOperatorFixture"], "passed")
            self.assertFalse(result["deploymentAuthorized"])
            self.assertFalse(result["productionModified"])
            self.assertFalse(result["publicRegistrationAuthorized"])
            self.assertFalse(result["gameplayVerified"])
            self.assertEqual({p.name for p in root.iterdir()}, {archive.name, live.name})

if __name__ == "__main__":
    unittest.main()
