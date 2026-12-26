#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Disposable closed source swap and rollback regressions. No live paths."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import build_control_plane_bundle as builder
import rehearse_control_plane_bundle as qa
import plan_control_plane_upgrade as upgrade

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/plan_control_plane_upgrade.py"
NODE = Path(shutil.which("node") or "/unavailable").resolve()
FAKE_QA = {"nodeVersion": "fixture-only", "nodeTestsPassed": 1, "disposableOperatorFixture": "fixture-only"}


@unittest.skipUnless(sys.platform.startswith("linux") and os.getuid() != 0 and NODE.is_file(),
                     "normal Linux user and Node 24 required")
class ClosedSourceSwap(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.root = Path(cls.temp.name)
        cls.archive = cls.root / "approved.tar.gz"
        cls.sha = subprocess.check_output(["git", "rev-parse", "HEAD^{commit}"], text=True,
                                          cwd=ROOT).strip()
        builder.build(cls.sha, cls.archive)
        cls.digest = hashlib.sha256(cls.archive.read_bytes()).hexdigest()
        cls.files = qa.validate_archive(cls.archive, cls.sha, cls.digest)
        cls.args = [sys.executable, str(TOOL), "--archive", str(cls.archive),
                    "--source-sha", cls.sha, "--archive-sha256", cls.digest]

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_default_plan_does_not_materialize_or_execute(self):
        with mock.patch.object(qa, "materialize", side_effect=AssertionError("unexpected extraction")), \
                mock.patch.object(qa, "rehearsal", side_effect=AssertionError("unexpected execution")), \
                mock.patch.object(upgrade, "DisposableLayout", side_effect=AssertionError("unexpected layout")), \
                mock.patch.object(sys, "argv", self.args[1:]), mock.patch("builtins.print") as out:
            self.assertEqual(upgrade.main(), 0)
        result = json.loads(out.call_args.args[0])
        self.assertEqual(result["status"], "closed-upgrade-plan")
        self.assertEqual(result["sourceSha"], self.sha)
        self.assertFalse(result["liveUpgradeSupported"])
        self.assertFalse(result["deploymentAuthorized"])

    def test_no_live_path_or_injection_without_simulation(self):
        for extra in (["--live-root", str(self.root)], ["--fail-at", "health"]):
            child = subprocess.run([*self.args, *extra], capture_output=True, text=True)
            self.assertEqual(child.returncode, 2)
        self.assertEqual(list(self.root.iterdir()), [self.archive])

    def test_real_approved_archive_and_closed_QA(self):
        result = subprocess.run([*self.args, "--simulate"], capture_output=True, text=True, check=True)
        report = json.loads(result.stdout)
        self.assertEqual(report["status"], "simulation-passed")
        self.assertGreaterEqual(report["sourceQA"]["nodeTestsPassed"], len(qa.TEST_FILES))
        self.assertEqual(report["sourceQA"]["disposableOperatorFixture"], "passed")
        self.assertEqual(report["atomicExchangeCount"], 1)
        self.assertNotEqual(report["activeSourceDigest"], report["previousSourceDigest"])
        self.assertTrue(report["previousSourcePreserved"])
        self.assertTrue(report["syntheticPrivateStateUnchanged"])
        self.assertTrue(report["syntheticBackupVerified"])
        self.assertTrue(report["simulatedClosedHealth"])
        self.assertFalse(report["liveHealthVerified"])
        self.assertFalse(report["deploymentAuthorized"])
        self.assertFalse(report["gameplayVerified"])
        self.assertFalse(report["publicRegistrationAuthorized"])

    def test_failed_backup_and_candidate_never_swap(self):
        for fail_at in ("backup", "candidate"):
            with self.subTest(fail_at=fail_at), mock.patch.object(qa, "rehearsal") as qa_runner:
                report = upgrade.simulate(self.files, NODE, fail_at)
                qa_runner.assert_not_called()
                self.assertEqual(report["status"], "simulation-refused")
                self.assertEqual(report["failedGate"], fail_at)
                self.assertEqual(report["atomicExchangeCount"], 0)
                self.assertFalse(report["rollbackPerformed"])
                self.assertEqual(report["activeSourceDigest"], report["previousSourceDigest"])
                self.assertTrue(report["syntheticPrivateStateUnchanged"])

    def test_failed_qa_never_swaps(self):
        with mock.patch.object(qa, "rehearsal", side_effect=qa.RehearsalError("fixture QA failure")):
            report = upgrade.simulate(self.files, NODE)
        self.assertEqual(report["failedGate"], "source-QA")
        self.assertEqual(report["atomicExchangeCount"], 0)
        self.assertTrue(report["previousSourcePreserved"])

    def test_interruption_and_health_failure_reverse_atomic_exchange(self):
        for fail_at in ("post-swap", "health"):
            with self.subTest(fail_at=fail_at), mock.patch.object(qa, "rehearsal", return_value=FAKE_QA):
                report = upgrade.simulate(self.files, NODE, fail_at)
                self.assertEqual(report["status"], "simulation-refused")
                self.assertEqual(report["atomicExchangeCount"], 2)
                self.assertTrue(report["rollbackPerformed"])
                self.assertEqual(report["activeSourceDigest"], report["previousSourceDigest"])
                self.assertTrue(report["previousSourcePreserved"])
                self.assertTrue(report["syntheticPrivateStateUnchanged"])
                self.assertFalse(report["simulatedClosedHealth"])

    def test_fsync_error_after_exchange_still_rolls_back(self):
        actual = os.fsync
        calls = 0
        def first_fails(fd):
            nonlocal calls
            calls += 1
            if calls == 1:
                raise OSError("synthetic directory sync failed after exchange")
            actual(fd)
        with mock.patch.object(qa, "rehearsal", return_value=FAKE_QA), mock.patch.object(os, "fsync", first_fails):
            report = upgrade.simulate(self.files, NODE)
        self.assertEqual(report["status"], "simulation-refused")
        self.assertEqual(report["failedGate"], "exchange")
        self.assertEqual(report["atomicExchangeCount"], 2)
        self.assertTrue(report["rollbackPerformed"])
        self.assertEqual(report["activeSourceDigest"], report["previousSourceDigest"])

    def test_unapproved_archive_never_executes(self):
        args = self.args.copy()
        args[-1] = "0" * 64
        with mock.patch.object(upgrade, "simulate", side_effect=AssertionError("unexpected simulation")), \
                mock.patch.object(sys, "argv", [*args[1:], "--simulate"]), mock.patch("builtins.print") as out:
            self.assertEqual(upgrade.main(), 2)
        self.assertEqual(json.loads(out.call_args.args[0])["status"], "closed-upgrade-refused")

if __name__ == "__main__":
    unittest.main()
