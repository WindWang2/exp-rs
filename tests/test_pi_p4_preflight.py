"""Acceptance preflight contracts (pi-sdk-1-12-and-acceptance-closure-202612).

`scripts/pi_p4_acceptance.py --preflight [--json]` must, on any host:
  - exit 0 whether or not the prerequisites are satisfied;
  - emit the matrix JSON (schema sicnu.pi-acceptance/1) with, for every row of
    the plan §9 acceptance matrix (plus the separately tracked real-cloud
    P4-REAL row): a recorded verdict, an evidence level, host runnability and
    the list of missing prerequisites each with a concrete remedy command;
  - never treat "variable is set" as "variable is usable": stage, tool and
    binary prerequisites are probed for real (existence + executability),
    and the credential variables are presence-only by contract, which the
    output must say explicitly;
  - never leak credential values, endpoints or model text (variable names of
    the credential roles are redacted from artifacts by the same policy as
    the driver's reports — see _TEST_ENV_NAMES).
"""
import contextlib
import importlib.util
import io
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("pi_p4_acceptance", ROOT / "scripts/pi_p4_acceptance.py")
driver = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(driver)

MATRIX_ROWS = (
    "sdk_model_compatible", "default_enforcement", "host_authority", "approval",
    "cancel_fault", "ndvi", "result_ui", "bilingual", "offline_relocation",
    "deps_licenses", "regression", "p4_real_stepfun",
)
VERDICTS = {"passed", "partial", "not-executed"}
MISSING_KINDS = {"env", "tool", "stage", "binary"}


CREDENTIAL_SENTINEL = "sk-sentinel-credential-value-9f3a"
CREDENTIAL_ENV = {"SICNU_PI_P4_API_KEY": CREDENTIAL_SENTINEL,
                  "SICNU_PI_P4_BASE_URL": "https://sentinel.invalid/v1",
                  "SICNU_PI_P4_MODEL": "sentinel-model-name"}


def run_preflight(extra_env=None, matrix_out=None, unset_env=None):
    """Invoke the driver's preflight path in-process with a scrubbed env."""
    matrix = Path(matrix_out or (tempfile.mkdtemp(prefix="pi-p4-preflight-") + "/matrix.json"))
    matrix.parent.mkdir(parents=True, exist_ok=True)
    arguments = ["--preflight", "--json", "--matrix-out", str(matrix)]
    env_patch = dict(CREDENTIAL_ENV)
    env_patch.update(extra_env or {})
    with patch.dict(os.environ, env_patch, clear=False):
        for name in unset_env or ():
            os.environ.pop(name, None)
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = driver.main_with_argv(arguments)
    text = stdout.getvalue()
    payload = json.loads(matrix.read_text(encoding="utf-8"))
    return code, payload, text, matrix


class PiP4PreflightTests(unittest.TestCase):
    def test_exit_code_is_zero_and_schema_holds(self):
        code, payload, _, _ = run_preflight()
        self.assertEqual(code, 0)
        self.assertEqual(payload["schema"], "sicnu.pi-acceptance/1")
        self.assertTrue(payload["generated_utc"])
        rows = {row["row"]: row for row in payload["rows"]}
        self.assertEqual(set(rows), set(MATRIX_ROWS))
        for row in rows.values():
            self.assertIn(row["verdict"], VERDICTS, row["row"])
            self.assertTrue(row["evidence_level"], row["row"])
            self.assertIsInstance(row["host_runnable"], bool, row["row"])
            for missing in row["missing"]:
                self.assertIn(missing["kind"], MISSING_KINDS, row["row"])
                self.assertTrue(missing["name"], row["row"])
                self.assertTrue(missing["remedy"], row["row"])

    def test_missing_prerequisites_carry_remedies(self):
        _, payload, _, _ = run_preflight(unset_env=list(CREDENTIAL_ENV))
        for row in payload["rows"]:
            if not row["host_runnable"]:
                self.assertTrue(row["missing"], f"row {row['row']} is not runnable and must list what it lacks")

    def test_fully_provisioned_host_exits_zero(self):
        # Every credential role present and both stage-grade env values valid:
        # the real-cloud row becomes runnable-but-not-executed. That is a
        # legitimate state and must not raise (adversarial review P2-8).
        with tempfile.TemporaryDirectory(prefix="pi-p4-preflight-provisioned-") as temporary:
            root = Path(temporary)
            code, payload, text, _ = run_preflight(extra_env={
                "SICNU_TEST_PI_PRODUCT_PREFIX": str(root),
                "SICNU_TEST_PYTHON_ENV_ROOT": str(root),
            })
        self.assertEqual(code, 0)
        real = next(row for row in payload["rows"] if row["row"] == "p4_real_stepfun")
        self.assertEqual(real["verdict"], "not-executed")
        self.assertTrue(real["host_runnable"])
        self.assertEqual(real["missing"], [])
        self.assertIn("p4_real_stepfun", text)

    def test_host_paths_are_deidentified(self):
        _, payload, text, matrix = run_preflight()
        for artifact in (json.dumps(payload), text, matrix.read_text(encoding="utf-8")):
            self.assertNotIn(str(ROOT), artifact)
            self.assertNotIn(str(Path.home()), artifact)
        self.assertIn("<repo>", matrix.read_text(encoding="utf-8"))

    def test_credential_values_never_leak(self):
        _, payload, text, matrix = run_preflight()
        for artifact in (json.dumps(payload), text, matrix.read_text(encoding="utf-8")):
            self.assertNotIn(CREDENTIAL_SENTINEL, artifact)
            self.assertNotIn("https://sentinel.invalid/v1", artifact)
            self.assertNotIn("sentinel-model-name", artifact)
            # The credential variable NAMES are scrubbed from artifacts too.
            self.assertNotIn("SICNU_PI_P4_API_KEY", artifact)
            self.assertNotIn("SICNU_PI_P4_BASE_URL", artifact)

    def test_real_row_reports_presence_only_and_missing_roles(self):
        credential_names = ["SICNU_PI_P4_API_KEY", "SICNU_PI_P4_BASE_URL", "SICNU_PI_P4_MODEL"]
        _, payload, _, _ = run_preflight(unset_env=credential_names)
        real = next(row for row in payload["rows"] if row["row"] == "p4_real_stepfun")
        self.assertEqual(real["verdict"], "not-executed")
        self.assertFalse(real["host_runnable"])
        names = {missing["name"] for missing in real["missing"]}
        # The three credential roles are presence-only; the prefix and the
        # managed python root are stage-grade prerequisites with real probes.
        for role in ("credential key", "credential endpoint", "credential model"):
            self.assertTrue(any(role in name for name in names), names)
        self.assertTrue(any("presence-only" in (missing.get("semantics") or "") for missing in real["missing"]))

    def test_presence_alone_does_not_satisfy_stage_prerequisites(self):
        # A set-but-bogus prefix/root must not make the GUI rows runnable.
        _, payload, _, _ = run_preflight(extra_env={
            "SICNU_TEST_PI_PRODUCT_PREFIX": "/nonexistent/pi-prefix",
            "SICNU_TEST_PYTHON_ENV_ROOT": "/nonexistent/python-env",
        })
        for row_id in ("host_authority", "ndvi", "result_ui", "bilingual"):
            row = next(item for item in payload["rows"] if item["row"] == row_id)
            self.assertFalse(row["host_runnable"], f"{row_id}: a bogus env value must not count as satisfied")
            self.assertTrue(row["missing"], f"{row_id}: bogus stage prerequisites must be listed")

    def test_verdict_and_runnability_are_separate_fields(self):
        _, payload, _, _ = run_preflight()
        for row in payload["rows"]:
            # A row recorded as executed on another host stays not-executed
            # here only through its own verdict; runnability is orthogonal.
            if row["verdict"] in ("passed", "partial"):
                self.assertTrue(row["evidence_anchor"], row["row"])

    def test_partial_row_check_definitions_are_subitem_bound(self):
        definitions = driver.partial_row_check_definitions()
        self.assertEqual(set(definitions), {"default_enforcement", "host_authority", "approval", "cancel_fault", "regression"})
        for row_id, checks in definitions.items():
            self.assertTrue(checks, row_id)
            for check in checks:
                self.assertTrue(check["id"], row_id)
                self.assertTrue(check["subitem"], row_id)
                self.assertTrue(check["title"], row_id)
                self.assertTrue(check["runner"], row_id)
                self.assertTrue(check["negative"], f"{row_id}:{check['id']} has no mutation/negative experiment")

    def test_preflight_matrix_rows_carry_check_results(self):
        code, payload, _, _ = run_preflight()
        self.assertEqual(code, 0)
        for row_id in ("default_enforcement", "host_authority", "approval", "cancel_fault", "regression"):
            row = next(item for item in payload["rows"] if item["row"] == row_id)
            self.assertIsInstance(row.get("checks"), list, row_id)
            self.assertTrue(row["checks"], row_id)
            for check in row["checks"]:
                self.assertIn(check["status"], {"passed", "failed", "not-executed"})
                self.assertTrue(check["subitem"])
                self.assertTrue(check["evidence_level"])
                self.assertTrue(check["evidence_anchor"])

    def test_stored_check_results_require_matching_input_fingerprint(self):
        row_id = "default_enforcement"
        definition = driver.partial_row_check_definitions()[row_id][0]
        rows = [{"row": row_id, "verdict": "partial", "evidence_level": "test", "evidence_anchor": "old"}]
        stored = {row_id: {"report_anchor": "report", "checks": [
            {"id": definition["id"], "status": "passed", "evidence_anchor": "evidence", "detail": "fresh",
             "input_fingerprint": "matching"}]}}
        host = {"binaries": {}, "stages": None}
        with patch.object(driver, "_stored_row_results", return_value=stored), \
             patch.object(driver, "_check_input_fingerprint", return_value="matching"):
            driver.attach_check_results(rows, ROOT, host, ROOT / "build-managed")
        self.assertEqual(rows[0]["checks"][0]["status"], "passed")
        # Only one of the row's checks is present in this focused fixture, so
        # the row itself remains partial; the assertion target is freshness.
        self.assertEqual(rows[0]["verdict"], "partial")

        rows = [{"row": row_id, "verdict": "partial", "evidence_level": "test", "evidence_anchor": "old"}]
        with patch.object(driver, "_stored_row_results", return_value=stored), \
             patch.object(driver, "_check_input_fingerprint", return_value="changed"):
            driver.attach_check_results(rows, ROOT, host, ROOT / "build-managed")
        self.assertEqual(rows[0]["checks"][0]["status"], "not-executed")
        self.assertIn("stale", rows[0]["checks"][0]["detail"])
        self.assertEqual(rows[0]["verdict"], "partial")

    def test_secret_redaction_does_not_eat_task_identifiers(self):
        driver.REDACTIONS = driver.build_redactions()
        self.assertEqual(driver.scrub("gui-task-rows task_parameters"), "gui-task-rows task_parameters")
        self.assertEqual(driver.scrub("sk-test-credential"), "[redacted]")

    def test_row_mode_is_independent_from_fixture_language_mode(self):
        report = {"schema": "sicnu.pi-acceptance-row/1", "row": "regression", "status": "passed", "checks": []}
        with patch.object(driver, "run_acceptance_row", return_value=(report, 0)) as run_row:
            stdout = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                code = driver.main_with_argv(["--row", "regression"])
        self.assertEqual(code, 0)
        run_row.assert_called_once()
        self.assertIn("regression", stdout.getvalue())


if __name__ == "__main__":
    unittest.main()
