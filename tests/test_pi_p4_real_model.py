#!/usr/bin/env python3
"""Real-model P4 acceptance gate (pi-p4-p5-acceptance-default).

Default-skip wrapper around scripts/pi_p4_acceptance.py --real:

    SICNU_PI_P4_REAL=1 python tests/test_pi_p4_real_model.py

Without the gate the case skips (exit 0) so regular suites are unaffected.
With the gate it runs one real-model acceptance pass through the driver script
and checks the report structure plus the artifact redaction policy. The
driver itself exits 3 with status not-executed when the credential/stage
environment is absent; credentials are only ever read from the environment
and are never logged or persisted.
"""
import json
import os
import re
import subprocess
import sys
import unittest
from pathlib import Path

REAL_GATE = "SICNU_PI_P4_REAL"

# Same redaction contract as scripts/pi_p4_acceptance.py: credential values and
# credential variable names must not appear in any written artifact.
_REDACTIONS = [
    re.compile(r"sk-[A-Za-z0-9_\-]+"),
    re.compile(r"[A-Za-z0-9_]*_API_?KEY"),
    re.compile(r"[A-Za-z0-9_]*_BASE_?URL"),
]


def extract_report_paths(stdout):
    # Both driver formats contain "report: " (scripts/pi_p4_acceptance.py:695
    # "P4 real acceptance not executed (report: <p>.json)" and :771
    # "P4 acceptance report: <p>.json (status: ...)"). A single regex over the
    # whole stdout returns matches in emission order (no findall concat order bug).
    return re.findall(r"report:\s*(\S+?\.json)", stdout)


class TestPiP4RealModel(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if os.environ.get(REAL_GATE) != "1":
            raise unittest.SkipTest(f"real-model P4 acceptance runs only with {REAL_GATE}=1")

    def test_acceptance_driver_report(self):
        repo = Path(__file__).resolve().parents[1]
        result = subprocess.run(
            [sys.executable, str(repo / "scripts" / "pi_p4_acceptance.py"),
             "--language", "en", "--runs", "1", "--real"],
            capture_output=True, text=True, timeout=3300,
        )
        self.assertIn(
            result.returncode, (0, 3),
            f"driver exit {result.returncode}\n{result.stdout}\n{result.stderr}",
        )
        # TE-10-F01: driver writes report-en-real.json on its not-executed branch
        # (line 693) but report-en.json on its executed completion branch (line 769).
        # Parse the report path actually printed by THIS run (never a stale file
        # from an earlier run, and never hardcoded to only one of the two names).
        printed = extract_report_paths(result.stdout)
        self.assertTrue(printed, f"driver printed no report path:\n{result.stdout[-500:]}")
        report_path = Path(printed[-1])
        self.assertTrue(report_path.is_file(), f"driver wrote no report at {report_path}")
        report = json.loads(report_path.read_text(encoding="utf-8"))
        self.assertEqual(report.get("schema"), "sicnu.pi-p4-acceptance-report/1")
        self.assertIn(report.get("status"), ("passed", "failed", "not-executed"))
        if report["status"] == "passed":
            self.assertTrue(report.get("runs"), "passed report carries no runs")
            for run in report["runs"]:
                self.assertEqual(run["status"], "passed")
                self.assertIn(run.get("evidence", {}).get("metrics", {}).get("cost_status"), ("unpriced",))
        for pattern in _REDACTIONS:
            self.assertIsNone(pattern.search(report_path.read_text(encoding="utf-8")),
                              f"report leaked a credential pattern: {pattern.pattern}")


if __name__ == "__main__":
    unittest.main()
