#!/usr/bin/env python3
"""Runs the real freestanding compile/link regression fixtures."""

from __future__ import annotations

import importlib.util
import sys
import unittest
from pathlib import Path

RUNNER_PATH = Path(__file__).resolve().parents[1] / "run_freestanding_fixtures.py"
SPEC = importlib.util.spec_from_file_location("run_freestanding_fixtures", RUNNER_PATH)
assert SPEC is not None and SPEC.loader is not None
RUNNER = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = RUNNER
SPEC.loader.exec_module(RUNNER)


class FreestandingFixtureTests(unittest.TestCase):
    def test_all_compile_and_link_fixtures(self) -> None:
        report = RUNNER.run_fixtures()
        if report["status"] == "BLOCKED":
            self.skipTest(report.get("blocked_reason", "compiler unavailable"))
        self.assertEqual(report["status"], "PASS", report)
        self.assertEqual(report["failed"], 0, report)
        ids = {item["id"] for item in report["fixtures"]}
        self.assertEqual(ids, {f"{index:02d}" for index in range(1, 13)})
        for item in report["fixtures"]:
            self.assertIn(item["status"], {"PASS", "SKIPPED"}, item)


if __name__ == "__main__":
    unittest.main()
