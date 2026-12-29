#!/usr/bin/env python3
"""test_operators_processing_direction.py — pins operators -> processing at zero.

Reads the module include report (`scripts/dev/modules.py includes --json`) and
fails when any operators -> processing cross-module include directive exists
(arch-debt-layer2 WP C: the leaf operator layer must not reach up into the
processing framework). The reverse direction (processing -> operators) is
legal: processing consumes the operator SPI through declared seams.

Run standalone (repo root):

    python3 -I -B tests/test_operators_processing_direction.py -v

(the script form, not `-m unittest tests.…`: `-I` implies `-P`, so the
working directory is not on sys.path and the package spelling cannot import)

Registered as the ctest lane ``operators_processing_direction``.
"""

from __future__ import annotations

import json
import subprocess
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent


def include_report() -> dict:
    proc = subprocess.run(
        [sys.executable, "-I", "-B", "scripts/dev/modules.py", "includes", "--json"],
        cwd=REPO,
        capture_output=True,
        text=True,
        timeout=120,
    )
    if proc.returncode != 0:
        raise AssertionError(
            f"modules.py includes --json failed (exit {proc.returncode}):\n{proc.stderr}"
        )
    return json.loads(proc.stdout)


class OperatorsProcessingDirectionTest(unittest.TestCase):
    def test_report_runs(self) -> None:
        report = include_report()
        self.assertIn("pairs", report)
        self.assertIn("cross_module_includes", report)

    def test_operators_to_processing_is_zero(self) -> None:
        report = include_report()
        offenders = [
            pair
            for pair in report["pairs"]
            if pair["from"] == "operators" and pair["to"] in ("processing", "task_center")
        ]
        self.assertEqual(
            offenders,
            [],
            "operators must not include processing/task_center headers; "
            f"found: {offenders}",
        )


if __name__ == "__main__":
    unittest.main()
