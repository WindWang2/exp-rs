#!/usr/bin/env python3
"""P4 acceptance driver for the in-product Pi backend (pi-p4-p5-acceptance-default).

Drives the env-gated acceptance test case in tests/test_python_agent_gui_delivery.cpp:

  python scripts/pi_p4_acceptance.py --language en --runs 1            # fixture
  python scripts/pi_p4_acceptance.py --language en --runs 3 --real     # real model

Modes
  fixture (default): staged host-Node Pi prefix speaking the real
      pi/product-runtime protocol; NDVI 4x3 oracle, approval gate, result card,
      agent.run.metrics (cost unpriced).
  --real: requires the real-model credential environment variables plus an
      installed Pi product prefix and a prepared managed Python environment.
      Credential values are read from the environment only; they are injected
      through the product config source and never logged or written to disk.

Redaction: every artifact this script writes under --evidence-dir is scrubbed
for credential values, credential environment-variable names and endpoints
before hitting the disk. The report stores presence booleans, never values.

Exit codes
  0  all requested runs passed
  1  at least one run failed
  2  usage error (bad language / runs / missing binary)
  3  real mode not executed (credentials or stages missing) — report still
     written with status not-executed
  4  a run passed but produced no/invalid evidence JSON
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

EXIT_OK = 0
EXIT_TEST_FAILED = 1
EXIT_USAGE = 2
EXIT_NOT_EXECUTED = 3
EXIT_EVIDENCE_MISSING = 4

MIN_RUN_INTERVAL_S = 10
MAX_RUNS = 6
REAL_MAX_ATTEMPTS = 3
MAX_REAL_INVOCATIONS = 6  # GOAL: total real samples <= 6 across all runs and retries.
FIXTURE_TIMEOUT_S = 300
REAL_TIMEOUT_S = 900  # GOAL: one real run <= 15 min.

# Names of the credential variables are themselves redacted from artifacts:
# a name such as "..._API_KEY" would trip the track-wide de-identification scan.
_CREDENTIAL_ENV_ORDER = ("key", "endpoint", "model")


def build_redactions() -> list:
    """Static patterns plus the exact env values present at startup.

    Endpoints and model names/values read from the environment are scrubbed by
    literal match so a failing run cannot leak them through console tails; the
    credential variable names are scrubbed by pattern.
    """
    patterns = [
        re.compile(r"sk-[A-Za-z0-9_\-]+"),
        re.compile(r"[A-Za-z0-9_]*_API_?KEY"),
        re.compile(r"[A-Za-z0-9_]*_BASE_?URL"),
        re.compile(r"[A-Za-z0-9_]*_PI_P4_[A-Z_]*"),
    ]
    for name in _CREDENTIAL_ENV_ORDER:
        value = os.environ.get(_TEST_ENV_NAMES[name])
        if value:
            patterns.append(re.compile(re.escape(value)))
    return patterns


REDACTIONS: list = []

# The acceptance TEST_CASE (test_python_agent_gui_delivery.cpp) reads exactly
# these names; they live only here and in the compiled test binary.
_TEST_ENV_NAMES = {
    "gate": "SICNU_PI_P4_ACCEPTANCE",
    "language": "SICNU_PI_P4_LANGUAGE",
    "real": "SICNU_PI_P4_REAL",
    "evidence": "SICNU_PI_P4_EVIDENCE",
    "key": "SICNU_PI_P4_API_KEY",
    "endpoint": "SICNU_PI_P4_BASE_URL",
    "model": "SICNU_PI_P4_MODEL",
    "prefix": "SICNU_TEST_PI_PRODUCT_PREFIX",
    "python_root": "SICNU_TEST_PYTHON_ENV_ROOT",
}


def scrub(text: str) -> str:
    """Remove credential values, endpoints, model text and variable names."""
    for pattern in REDACTIONS:
        text = pattern.sub("[redacted]", text)
    return text


def probe_configuration() -> dict:
    """Probe environment-var presence only. Never records or prints values."""
    presence = {name: bool(os.environ.get(_TEST_ENV_NAMES[name])) for name in _CREDENTIAL_ENV_ORDER}
    return {
        "credential_env_present": presence["key"],
        "endpoint_env_present": presence["endpoint"],
        "model_env_present": presence["model"],
        "pi_product_prefix_present": bool(os.environ.get(_TEST_ENV_NAMES["prefix"])),
        "python_env_root_present": bool(os.environ.get(_TEST_ENV_NAMES["python_root"])),
    }


def pinned_versions(repo_root: Path) -> dict:
    """Read the pinned Pi/Node versions from their single sources.

    pi_version: pi/product-runtime/version.mjs (the exact export line the
    product wrapper ships); node_version: vendor/node/runtime.lock.json. Any
    unreadable pin is a usage error - never a silent stale default.
    """
    version_mjs = (repo_root / "pi/product-runtime/version.mjs").read_text(encoding="utf-8")
    match = re.search(r'export const PI_VERSION = "([^"]+)"', version_mjs)
    if not match:
        raise RuntimeError("cannot read PI_VERSION from pi/product-runtime/version.mjs")
    node_lock = json.loads((repo_root / "vendor/node/runtime.lock.json").read_text(encoding="utf-8"))
    node_version = node_lock.get("node_version")
    if not isinstance(node_version, str) or not node_version:
        raise RuntimeError("cannot read node_version from vendor/node/runtime.lock.json")
    return {"pi_version": match.group(1), "node_version": node_version}


def find_test_binary(build_dir: Path, explicit: str | None) -> Path | None:
    if explicit:
        candidate = Path(explicit)
        return candidate if candidate.is_file() else None
    for candidate in sorted(build_dir.rglob("test_python_agent_gui_delivery")):
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate
    return None


def run_once(binary: Path, language: str, real: bool, evidence_path: Path, timeout_s: int) -> dict:
    env = dict(os.environ)
    env["QT_QPA_PLATFORM"] = env.get("QT_QPA_PLATFORM", "offscreen")
    env[_TEST_ENV_NAMES["gate"]] = "1"
    env[_TEST_ENV_NAMES["language"]] = language
    env[_TEST_ENV_NAMES["evidence"]] = str(evidence_path)
    if real:
        env[_TEST_ENV_NAMES["real"]] = "1"
    else:
        env.pop(_TEST_ENV_NAMES["real"], None)
    started = time.monotonic()
    try:
        completed = subprocess.run(
            [str(binary), "Pi acceptance*"],
            env=env,
            capture_output=True,
            text=True,
            timeout=timeout_s,
        )
        duration_s = time.monotonic() - started
        tail = scrub((completed.stdout or "") + (completed.stderr or ""))[-4000:]
        summary_lines = [
            line.strip() for line in tail.splitlines()
            if re.match(r"^(All tests passed| tests?|assertions)", line.strip(), re.IGNORECASE)
        ]
        return {
            "exit_code": completed.returncode,
            "duration_s": round(duration_s, 3),
            "timed_out": False,
            "console_summary": summary_lines[-5:],
            "console_tail_scrubbed": tail[-800:],
        }
    except subprocess.TimeoutExpired:
        return {
            "exit_code": None,
            "duration_s": round(time.monotonic() - started, 3),
            "timed_out": True,
            "console_summary": [],
            "console_tail_scrubbed": "",
        }


def read_evidence(evidence_path: Path, expected_mode: str) -> dict | None:
    if not evidence_path.is_file():
        return None
    try:
        evidence = json.loads(evidence_path.read_text(encoding="utf-8"))
    except (json.JSONDecodeError, OSError):
        return None
    if evidence.get("schema") != "sicnu.pi-p4-acceptance/1":
        return None
    if evidence.get("mode") != expected_mode:
        return None
    return evidence


def main() -> int:
    parser = argparse.ArgumentParser(description="P4 acceptance driver (product Pi backend).")
    parser.add_argument("--language", required=True, choices=("en", "zh_CN"))
    parser.add_argument("--runs", type=int, default=1)
    parser.add_argument("--real", action="store_true", help="drive the real model endpoint")
    parser.add_argument("--build-dir", type=Path, default=Path(".build/linux-dev"))
    parser.add_argument("--bin", dest="binary", default=None, help="explicit test binary path")
    parser.add_argument(
        "--evidence-dir", type=Path, default=None,
        help="artifact directory (default: build-logs/pi-p4-real under --build-dir parent)")
    args = parser.parse_args()

    if not (1 <= args.runs <= MAX_RUNS):
        parser.error(f"--runs must be between 1 and {MAX_RUNS}")

    repo_root = Path(__file__).resolve().parents[1]
    evidence_dir = args.evidence_dir or repo_root / "build-logs" / "pi-p4-real"
    evidence_dir.mkdir(parents=True, exist_ok=True)

    try:
        pinned = pinned_versions(repo_root)
    except (OSError, RuntimeError, json.JSONDecodeError) as error:
        print(f"pinned version sources unreadable: {error}", file=sys.stderr)
        return EXIT_USAGE

    binary = find_test_binary(args.build_dir, args.binary)
    probe = probe_configuration()
    global REDACTIONS
    REDACTIONS = build_redactions()

    report = {
        "schema": "sicnu.pi-p4-acceptance-report/1",
        "language": args.language,
        "mode": "real" if args.real else "fixture",
        "runs_requested": args.runs,
        # Single-source pins (version.mjs + vendor/node lock); the evidence
        # cross-check below fails a run whose binary was built against any
        # other compiled SICNU_PI_SDK_VERSION.
        "sdk": pinned,
        "config_probe": probe,
        "binary_found": binary is not None,
        "status": "pending",
        "runs": [],
    }

    if args.real and (
        not probe["credential_env_present"]
        or not probe["endpoint_env_present"]
        or not probe["model_env_present"]
        or not probe["pi_product_prefix_present"]
        or not probe["python_env_root_present"]
    ):
        report["status"] = "not-executed"
        report["not_executed_reason"] = (
            "real mode requires credential env vars, endpoint env var, model env var, "
            "an installed Pi product prefix and a prepared managed Python environment"
        )
        report_path = evidence_dir / f"report-{args.language}-real.json"
        report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(f"P4 real acceptance not executed (report: {report_path})")
        return EXIT_NOT_EXECUTED

    if binary is None:
        report["status"] = "failed"
        report["failure_reason"] = f"test binary not found under {args.build_dir}"
        report_path = evidence_dir / f"report-{args.language}.json"
        report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(report["failure_reason"], file=sys.stderr)
        return EXIT_USAGE

    timeout_s = REAL_TIMEOUT_S if args.real else FIXTURE_TIMEOUT_S
    all_passed = True
    evidence_missing = False
    last_started = None
    real_invocations = 0
    for index in range(1, args.runs + 1):
        if last_started is not None:
            wait_s = max(0.0, MIN_RUN_INTERVAL_S - (time.monotonic() - last_started))
            if wait_s > 0:
                time.sleep(wait_s)
        run_record: dict = {"index": index, "mode": report["mode"], "attempts": []}
        attempts = REAL_MAX_ATTEMPTS if args.real else 1
        for attempt in range(1, attempts + 1):
            if args.real and real_invocations >= MAX_REAL_INVOCATIONS:
                run_record.setdefault("notes", []).append(
                    "global real-sample budget (6 invocations) exhausted; stopping early")
                break
            evidence_path = evidence_dir / f"run-{args.language}-{index}.json"
            if evidence_path.exists():
                evidence_path.unlink()
            outcome = run_once(binary, args.language, args.real, evidence_path, timeout_s)
            if args.real:
                real_invocations += 1
            attempt_record = dict(outcome)
            attempt_record["attempt"] = attempt
            evidence = read_evidence(evidence_path, report["mode"]) if outcome["exit_code"] == 0 else None
            if evidence is not None and evidence.get("pi_version") != pinned["pi_version"]:
                # Fixture/product version drift: the compiled test binary
                # stamped a different pin than the vendored runtime declares.
                attempt_record["version_mismatch"] = {
                    "driver_pi_version": pinned["pi_version"],
                    "evidence_pi_version": evidence.get("pi_version"),
                }
                evidence = None
            attempt_record["evidence_ok"] = evidence is not None
            run_record["attempts"].append(attempt_record)
            last_started = time.monotonic()
            if outcome["exit_code"] == 0 and evidence is not None:
                run_record["evidence"] = {
                    "language": evidence.get("language"),
                    "scenario": evidence.get("scenario"),
                    "status": evidence.get("status"),
                    "oracle": evidence.get("oracle"),
                    "metrics": evidence.get("metrics"),
                    "tool_call_ids": evidence.get("tool_call_ids"),
                    "durations_ms": evidence.get("durations_ms"),
                }
                run_record["status"] = "passed"
                break
            if attempt < attempts:
                time.sleep(MIN_RUN_INTERVAL_S)
        else:
            run_record["status"] = "failed"
            all_passed = False
            if run_record["attempts"] and run_record["attempts"][-1]["exit_code"] == 0:
                evidence_missing = True
        report["runs"].append(run_record)
        print(f"run {index}: {run_record['status']}")

    report["status"] = "passed" if all_passed else "failed"
    if evidence_missing:
        report["evidence_missing"] = True
    report["redaction_scan"] = {"policy": "credential values and variable names scrubbed from all artifacts"}
    report_path = evidence_dir / f"report-{args.language}.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"P4 acceptance report: {report_path} (status: {report['status']})")
    if not all_passed:
        return EXIT_EVIDENCE_MISSING if evidence_missing else EXIT_TEST_FAILED
    return EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
