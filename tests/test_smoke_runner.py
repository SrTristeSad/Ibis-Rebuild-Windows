#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Regression tests for CI supervision, independent of Qt/Krita."""
import contextlib
import importlib.util
import io
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    "smoke_runner", Path(__file__).resolve().parents[1] / "scripts/run-windows-smoke.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class SmokeRunnerTests(unittest.TestCase):
    def run_results(self, results):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "result.txt"
            with patch.object(runner.subprocess, "run", side_effect=results) as process, \
                    contextlib.redirect_stdout(io.StringIO()):
                result = runner.run_suite("dummy.exe", log)
            return result, log.read_text(), process.call_count

    def test_success(self):
        result, log, calls = self.run_results([
            subprocess.CompletedProcess([], 0, b"layers\ntext\n", runner.START),
            subprocess.CompletedProcess([], 0, b"", runner.START + b"\nPASS layers\n"),
            subprocess.CompletedProcess([], 0, b"", runner.START + b"\nPASS text\n"),
        ])
        self.assertEqual((result, calls), (0, 3))
        self.assertIn("Passed 2/2 groups", log)

    def test_assertion_does_not_skip_next_group_or_trigger_native_rebuild(self):
        result, log, calls = self.run_results([
            subprocess.CompletedProcess([], 0, b"layers\ntext\n", runner.START),
            subprocess.CompletedProcess([], 1, b"", runner.START + b"\nFAIL layers\n"),
            subprocess.CompletedProcess([], 0, b"", runner.START + b"\nPASS text\n"),
        ])
        self.assertEqual((result, calls), (1, 3))
        self.assertIn("Passed 1/2 groups; failed: layers", log)

    def test_real_loader_exit_retains_status(self):
        result, log, calls = self.run_results([
            subprocess.CompletedProcess([], 0xC0000135, b"", b""),
        ])
        self.assertEqual((result, calls), (runner.BEFORE_MAIN, 1))
        self.assertIn("0xC0000135", log)

    def test_runner_error_is_not_loader_failure(self):
        result, log, calls = self.run_results([FileNotFoundError("missing executable")])
        self.assertEqual((result, calls), (1, 1))
        self.assertIn("missing executable", log)

    def test_crash_and_timeout_do_not_skip_following_groups(self):
        result, log, calls = self.run_results([
            subprocess.CompletedProcess([], 0, b"layers\ntext\nfilters\n", runner.START),
            subprocess.CompletedProcess([], 0xC0000005, b"", runner.START),
            subprocess.TimeoutExpired([], 180, stderr=runner.START),
            subprocess.CompletedProcess([], 0, b"", runner.START + b"\nPASS filters\n"),
        ])
        self.assertEqual((result, calls), (1, 4))
        self.assertIn("Passed 1/3 groups; failed: layers, text", log)


if __name__ == "__main__":
    unittest.main()
