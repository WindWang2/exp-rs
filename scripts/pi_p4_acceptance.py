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
  --local-service: drives the REAL product runtime (prepared pi-product prefix
      over the prepared pi-sdk Node) through a loopback OpenAI-compatible
      service (pi/product-runtime/test/fixtures/openai_server_acceptance.mjs)
      using the private sicnu.pi/1 protocol. This driver is the protocol host:
      it initializes the session, answers host-tool requests and records the
      model/usage/tool/terminal frames. Covers the "SDK 与模型兼容" matrix row:
      multi-turn, streamed tool arguments, provider error, usage and terminal
      states, with scripted deterministic responses (no credentials, no cloud).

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
import hashlib
import json
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from urllib.parse import urlsplit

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
LOCAL_TIMEOUT_S = 300  # GOAL: one local-service Pi loop sample <= 5 min.
LOCAL_SAMPLE_COUNT = 3  # Fixed suite: tool loop + session follow-up + provider error.
LOCAL_PROTOCOL = "sicnu.pi/1"
LOCAL_TOOL_RESULT = {
    "status": "success",
    "output": "workspace/acceptance_ndvi.tif",
    "assetId": "local-service-asset-1",
    "statistics": {"valid_pixels": 9, "changed_pixels": 4},
}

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
        re.compile(r"(?<![A-Za-z0-9])sk-[A-Za-z0-9_\-]+"),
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


def deidentify_paths(text: str, repo_root: Path) -> str:
    """Replace host paths (the repository root and the home directory) with
    placeholders so evidence files carry no user-directory paths."""
    for path, placeholder in ((str(repo_root), "<repo>"), (str(Path.home()), "<home>")):
        if path:
            text = text.replace(path, placeholder).replace(json.dumps(path)[1:-1], placeholder)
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


# ---------------------------------------------------------------------------
# local-service mode: the real product runtime (main.mjs over the prepared
# pi-product/pi-sdk stages) driven through the loopback acceptance service.
# The expectations below mirror the fixture contract in
# pi/product-runtime/test/fixtures/openai_server_acceptance.mjs (TOOL_NAME /
# TOOL_ARGUMENTS / ANSWER_TEXT / USAGE_TOKENS); a fixture drift fails the
# sample loudly instead of passing vacuously.
# ---------------------------------------------------------------------------

ACCEPTANCE_FIXTURE_REL = Path("pi/product-runtime/test/fixtures/openai_server_acceptance.mjs")
LOCAL_SYSTEM_PROMPT = "You are the Sicnu Geo RS acceptance assistant; use the provided tools when asked."
LOCAL_TOOL = {
    "name": "rs_spectral_index",
    "canonicalId": "rs:spectral_index",
    "description": "Compute a normalized difference vegetation index raster (acceptance fixture).",
    "parameters": {
        "type": "object",
        "properties": {
            "input": {"type": "string"},
            "output": {"type": "string"},
            "index": {"type": "string"},
            "red": {"type": "integer"},
            "nir": {"type": "integer"},
        },
        "required": ["input", "output", "index", "red", "nir"],
    },
}
# Byte-for-byte the fixture's TOOL_ARGUMENTS: the sample asserts the product
# reassembled the streamed SSE fragments into exactly this object.
LOCAL_EXPECTED_TOOL_ARGUMENTS = {
    "input": "workspace/before.tif",
    "output": "workspace/acceptance_ndvi.tif",
    "index": "NDVI",
    "red": 1,
    "nir": 2,
}
LOCAL_EXPECTED_USAGE = {"input": 30, "output": 20, "cacheRead": 0, "cacheWrite": 0, "totalTokens": 50}


def _local_child_env() -> dict:
    """Child env for the product Node: no injection channels from this shell."""
    env = dict(os.environ)
    for key in ("NODE_OPTIONS", "NODE_PATH"):
        env.pop(key, None)
    return env


def find_managed_stages(managed_root: Path, repo_root: Path) -> dict | None:
    """Locate the prepared stage inputs (scripts/ci/prepare_managed_env.sh layout)."""
    candidates = {
        "node": managed_root / "pi-sdk/libexec/sicnu-geo-rs/node/node",
        "sdk_root": managed_root / "pi-sdk",
        "sdk_receipt": managed_root / "pi-sdk/share/sicnu-geo-rs/pi-runtime.json",
        "node_modules": managed_root / "pi-sdk/libexec/sicnu-geo-rs/pi-agent/node_modules",
        "product_receipt": managed_root / "pi-product/share/sicnu-geo-rs/pi-product.json",
        "product_dir": managed_root / "pi-product/libexec/sicnu-geo-rs/pi-product",
        "fixture": repo_root / ACCEPTANCE_FIXTURE_REL,
    }
    if all(path.exists() for path in candidates.values()):
        return candidates
    return None


def assemble_install_prefix(stages: dict, workspace: Path, repo_root: Path) -> Path:
    """Assemble a self-contained PiRuntime + PiProduct install prefix.

    The staged prepare outputs keep the two components separate; the installed
    application carries both under one prefix. Copy every receipted SDK root as
    real bytes (the product verifier rejects symlinks), then run the existing
    full-install verifier before the protocol driver starts.
    """
    prefix = workspace / "install"
    share = prefix / "share/sicnu-geo-rs"
    libexec = prefix / "libexec/sicnu-geo-rs"
    share.mkdir(parents=True)
    libexec.mkdir(parents=True)
    shutil.copyfile(stages["sdk_receipt"], share / "pi-runtime.json")
    shutil.copyfile(stages["product_receipt"], share / "pi-product.json")
    for relative in ("libexec/sicnu-geo-rs/node", "libexec/sicnu-geo-rs/pi-agent",
                     "share/sicnu-geo-rs/pi"):
        shutil.copytree(stages["sdk_root"] / relative, prefix / relative)
    shutil.copytree(stages["product_dir"], libexec / "pi-product")
    verified = subprocess.run(
        [sys.executable, "-I", "-B", str(repo_root / "scripts/prepare_pi_product.py"),
         "--verify-install", str(prefix)],
        cwd=str(repo_root), capture_output=True, text=True, timeout=900)
    if verified.returncode != 0:
        raise RuntimeError("assembled Pi install prefix failed full receipt verification")
    return prefix


class LocalProtocolViolation(RuntimeError):
    pass


class LocalProductSession:
    """sicnu.pi/1 host side for one real product main.mjs child.

    Sends the exact envelope the product validates (strict sequential seq,
    identity strings, exact key sets), records every inbound frame for the
    evidence, and answers host-tool requests with the structured acceptance
    result. Inbound frames queue on a reader thread; every await applies the
    remaining sample budget as its timeout.
    """

    def __init__(self, node: Path, main_mjs: Path, receipt: Path, workspace: Path,
                 profile: dict, prompt_timeout_s: int):
        self._prompt_timeout_s = prompt_timeout_s
        self._proc = subprocess.Popen(
            [str(node), str(main_mjs)], cwd=str(workspace),
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
            env=_local_child_env(), text=True, encoding="utf-8", bufsize=1)
        try:
            self._seq = 0
            self._in_seq = 0
            self.frames: list[dict] = []
            self._queue: queue.Queue = queue.Queue()
            self._reader = threading.Thread(target=self._read_stdout, daemon=True)
            self._reader.start()
            self._session_id = "local-service-acceptance"
            self._generation = "gen-acceptance-1"
            self.ready_metadata: dict = {}
            self._closed_reason = None
            sdk_receipt_sha256 = hashlib.sha256(receipt.read_bytes()).hexdigest()
            self._send("initialize", "", cwd=str(workspace), profile=profile,
                       systemPrompt=LOCAL_SYSTEM_PROMPT, tools=[dict(LOCAL_TOOL)],
                       toolRevision="acceptance-rev-1", sdkReceiptSha256=sdk_receipt_sha256)
            self._await_type("ready", prompt_timeout_s)
        except Exception:
            if self._proc.poll() is None:
                self._proc.kill()
            self._proc.wait(timeout=prompt_timeout_s)
            raise

    def _read_stdout(self) -> None:
        for line in self._proc.stdout:
            line = line.strip()
            if not line:
                continue
            try:
                frame = json.loads(line)
            except json.JSONDecodeError:
                continue
            self.frames.append(frame)
            self._queue.put(frame)

    def _send(self, type_: str, run_id: str, **fields) -> None:
        self._seq += 1
        frame = {"protocol": LOCAL_PROTOCOL, "sessionId": self._session_id,
                 "generation": self._generation, "runId": run_id, "seq": self._seq, "type": type_}
        frame.update(fields)
        self._proc.stdin.write(json.dumps(frame) + "\n")
        self._proc.stdin.flush()

    def _check_inbound(self, frame: dict) -> None:
        if frame.get("protocol") != LOCAL_PROTOCOL:
            raise LocalProtocolViolation(f"bad protocol on inbound frame: {frame.get('type')}")
        seq = frame.get("seq")
        if not isinstance(seq, int) or seq != self._in_seq + 1:
            raise LocalProtocolViolation(f"out-of-order inbound seq {seq} (expected {self._in_seq + 1})")
        self._in_seq = seq

    def _await_type(self, type_: str, timeout_s: int) -> dict:
        budget = time.monotonic() + timeout_s
        while True:
            remaining = budget - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"no {type_} frame within {timeout_s}s")
            try:
                frame = self._queue.get(timeout=min(remaining, 5.0))
            except queue.Empty:
                continue
            self._check_inbound(frame)
            if frame.get("type") == type_:
                return frame

    def run_prompt(self, run_id: str, text: str) -> dict:
        """Drive one prompt to its settled frame, answering host-tool requests."""
        record: dict = {"run_id": run_id, "model_requests": 0, "tool_requests": 0,
                        "tool_arguments_match": False, "usage_frames": [], "content_chars": 0,
                        "error_code": None, "settled": None}
        started = time.monotonic()
        self._send("prompt", run_id, text=text)
        budget = time.monotonic() + self._prompt_timeout_s
        while True:
            remaining = budget - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"run {run_id} did not settle within {self._prompt_timeout_s}s")
            try:
                frame = self._queue.get(timeout=min(remaining, 5.0))
            except queue.Empty:
                continue
            self._check_inbound(frame)
            kind = frame.get("type")
            if kind == "model.request":
                record["model_requests"] += 1
            elif kind == "tool.request":
                record["tool_requests"] += 1
                record["tool_arguments_match"] = frame.get("arguments") == LOCAL_EXPECTED_TOOL_ARGUMENTS
                record["tool_canonical_id"] = frame.get("canonicalId")
                self._send("tool.result", run_id, callId=frame["callId"], result=dict(LOCAL_TOOL_RESULT))
            elif kind == "content":
                record["content_chars"] += len(frame.get("text", ""))
            elif kind == "usage":
                record["usage_frames"].append(frame.get("usage"))
            elif kind == "error":
                record["error_code"] = frame.get("code")
            elif kind == "settled":
                record["settled"] = frame.get("status")
                record["duration_s"] = round(time.monotonic() - started, 3)
                return record
            elif kind in ("closed",):
                raise LocalProtocolViolation("session closed mid-run")

    def shutdown(self, timeout_s: int = 30) -> int:
        if self._proc.poll() is not None:
            return self._proc.returncode
        try:
            self._send("shutdown", "")
            closed = self._await_type("closed", timeout_s)
            self._closed_reason = closed.get("reason")
        except (OSError, TimeoutError, LocalProtocolViolation):
            self._closed_reason = None
            if self._proc.poll() is None:
                self._proc.kill()
                self._proc.wait(timeout=timeout_s)
        try:
            self._proc.stdin.close()
        except OSError:
            pass
        try:
            return self._proc.wait(timeout=timeout_s)
        except subprocess.TimeoutExpired:
            self._proc.kill()
            return self._proc.wait(timeout=timeout_s)


def run_local_service(args: argparse.Namespace, repo_root: Path, pinned: dict, evidence_dir: Path) -> tuple[dict, int]:
    managed_root = args.managed_root or (repo_root / "build-managed")
    report_path = evidence_dir / "report-local-service.json"
    report_path.unlink(missing_ok=True)
    report: dict = {
        "schema": "sicnu.pi-p4-acceptance-report/1",
        "mode": "local-service",
        "samples_requested": args.samples,
        "sdk": pinned,
        "binary_found": False,
        "status": "pending",
        "coverage": {
            "multi_turn": False,
            "streaming_tool_arguments": False,
            "error_response": False,
            "usage_reported": False,
            "terminal_states": False,
        },
        "runs": [],
    }
    stages = find_managed_stages(managed_root, repo_root)
    if stages is None:
        report["status"] = "not-executed"
        report["not_executed_reason"] = (
            "prepared managed stages not found; run scripts/ci/prepare_managed_env.sh "
            "(pi-sdk and pi-product stages are required)")
        report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(report["not_executed_reason"], file=sys.stderr)
        return report, EXIT_NOT_EXECUTED
    report["binary_found"] = True
    if not os.access(stages["node"], os.X_OK):
        report["status"] = "failed"
        report["failure_reason"] = "NodeNotExecutable"
        report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        return report, EXIT_TEST_FAILED

    workspace = Path(tempfile.mkdtemp(prefix="pi-p4-local-service-"))
    fixture_proc: subprocess.Popen | None = None
    active_sessions: list[LocalProductSession] = []
    try:
        prefix = assemble_install_prefix(stages, workspace, repo_root)
        report["install_verified"] = True
        main_mjs = prefix / "libexec/sicnu-geo-rs/pi-product/main.mjs"
        receipt = prefix / "share/sicnu-geo-rs/pi-runtime.json"

        fixture_proc = subprocess.Popen(
            [str(stages["node"]), str(stages["fixture"])],
            cwd=str(workspace), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, env=_local_child_env(), text=True, encoding="utf-8", bufsize=1)
        origin = None
        ready_lines: queue.Queue = queue.Queue()

        def read_fixture_origin() -> None:
            try:
                ready_lines.put(fixture_proc.stdout.readline())
            except Exception as error:  # reported generically; never include endpoint text
                ready_lines.put(error)

        threading.Thread(target=read_fixture_origin, daemon=True).start()
        try:
            line = ready_lines.get(timeout=30)
            if isinstance(line, str) and line.strip():
                payload = json.loads(line)
                candidate = payload.get("origin") if isinstance(payload, dict) else None
                parsed = urlsplit(candidate or "")
                if parsed.scheme == "http" and parsed.hostname == "127.0.0.1" and parsed.port:
                    origin = candidate
        except (queue.Empty, json.JSONDecodeError, ValueError):
            origin = None
        if not origin:
            raise LocalProtocolViolation("fixture origin unavailable")

        # Sample 1+2: one persistent session (model acc-loop) — the second
        # prompt proves session-level multi-turn without re-creation.
        loop_profile = {"baseUrl": origin, "model": "acc-loop", "apiKey": "public-acceptance-loopback",
                        "contextWindow": 32768, "maxTokens": 4096}
        loop_session = LocalProductSession(stages["node"], main_mjs, receipt, workspace,
                                           loop_profile, LOCAL_TIMEOUT_S)
        active_sessions.append(loop_session)
        ready_frames = sum(1 for frame in loop_session.frames if frame.get("type") == "ready")
        sample1 = loop_session.run_prompt("acc-run-1", "Compute the NDVI mask for the staged workspace rasters.")
        sample2 = loop_session.run_prompt("acc-run-2", "Summarize the delivered result without calling any tool.")
        loop_exit = loop_session.shutdown()
        samples = [
            {"name": "tool-loop", "settled": sample1["settled"], "model_requests": sample1["model_requests"],
             "tool_requests": sample1["tool_requests"], "tool_arguments_match": sample1["tool_arguments_match"],
             "tool_canonical_id": sample1.get("tool_canonical_id"), "usage_frames": sample1["usage_frames"],
             "error_code": sample1["error_code"], "content_chars": sample1["content_chars"],
             "duration_s": sample1["duration_s"], "session_exit_code": loop_exit},
            {"name": "session-followup", "settled": sample2["settled"], "model_requests": sample2["model_requests"],
             "tool_requests": sample2["tool_requests"], "usage_frames": sample2["usage_frames"],
             "error_code": sample2["error_code"], "content_chars": sample2["content_chars"],
             "duration_s": sample2["duration_s"], "ready_frames_before_followup": ready_frames},
        ]
        # Sample 3: a fresh session whose scripted provider answers refuse the
        # request (HTTP 429) — the error class of the matrix row.
        error_profile = dict(loop_profile, model="acc-error")
        error_session = LocalProductSession(stages["node"], main_mjs, receipt, workspace,
                                            error_profile, LOCAL_TIMEOUT_S)
        active_sessions.append(error_session)
        sample3 = error_session.run_prompt("acc-run-err", "Compute the NDVI mask; expect the scripted provider refusal.")
        error_exit = error_session.shutdown()
        samples.append({"name": "provider-error", "settled": sample3["settled"],
                        "model_requests": sample3["model_requests"], "error_code": sample3["error_code"],
                        "duration_s": sample3["duration_s"], "session_exit_code": error_exit})
        report["runs"] = samples

        usage_ok = all(
            any(usage == LOCAL_EXPECTED_USAGE for usage in sample["usage_frames"])
            for sample in samples[:2])
        coverage = {
            "multi_turn": (
                samples[0]["settled"] == "completed" and samples[0]["model_requests"] >= 2
                and samples[0]["content_chars"] > 0
                and samples[1]["settled"] == "completed" and samples[1]["content_chars"] > 0
                and samples[1].get("ready_frames_before_followup") == 1),
            "streaming_tool_arguments": (
                samples[0]["tool_requests"] >= 1 and samples[0]["tool_arguments_match"]
                and samples[0].get("tool_canonical_id") == LOCAL_TOOL["canonicalId"]),
            "error_response": (
                samples[2]["error_code"] == "MODEL_FAILED" and samples[2]["settled"] == "failed"),
            "usage_reported": usage_ok,
            "terminal_states": (
                samples[0]["settled"] == "completed" and samples[1]["settled"] == "completed"
                and samples[2]["settled"] == "failed"
                and loop_exit == 0 and error_exit == 0
                and loop_session._closed_reason == "shutdown"
                and error_session._closed_reason == "shutdown"),
        }
        report["coverage"] = coverage
        all_passed = len(samples) == LOCAL_SAMPLE_COUNT and all(coverage.values())
        report["status"] = "passed" if all_passed else "failed"
    except Exception as error:
        report["status"] = "failed"
        report["failure_reason"] = type(error).__name__
    finally:
        for session in active_sessions:
            try:
                session.shutdown(timeout_s=5)
            except Exception:
                if session._proc.poll() is None:
                    session._proc.kill()
                    session._proc.wait(timeout=10)
        if fixture_proc is not None:
            if fixture_proc.poll() is None:
                fixture_proc.terminate()
                try:
                    fixture_proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    fixture_proc.kill()
                    fixture_proc.wait(timeout=10)
            else:
                fixture_proc.wait(timeout=10)
        shutil.rmtree(workspace, ignore_errors=True)

    report["redaction_scan"] = {
        "policy": "credential values, loopback origin and model answer text are "
                  "never written; assertions only (see DECISIONS D8/D9)"}
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"P4 local-service acceptance report: {report_path} (status: {report['status']})")
    return report, EXIT_OK if report["status"] == "passed" else EXIT_TEST_FAILED




# ---------------------------------------------------------------------------
# --preflight: machine-readable acceptance-matrix status (WP B,
# pi-sdk-1-12-and-acceptance-closure-202612). For every row of the plan §9
# acceptance matrix (plus the separately tracked real-cloud P4-REAL row) it
# reports the recorded verdict with its evidence anchor, whether THIS host
# can execute the row's verification right now, and every missing
# prerequisite with a concrete remedy command. Verdicts describe recorded
# evidence and are maintained next to that evidence (EVIDENCE.md matrix);
# runnability and the missing list are always probed live. A credential
# variable that is merely set never satisfies a stage-grade prerequisite —
# presence-only prerequisites say so explicitly.
# ---------------------------------------------------------------------------

MATRIX_SCHEMA = "sicnu.pi-acceptance/1"

_CREDENTIAL_ROLE_LABELS = {
    "key": "credential key",
    "endpoint": "credential endpoint",
    "model": "credential model",
}
_ENV_NAME_REGISTRY = "scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES"


def _tool(name: str) -> str | None:
    return shutil.which(name)


def _first_executable(candidates: list) -> Path | None:
    for candidate in candidates:
        if candidate and Path(candidate).is_file() and os.access(candidate, os.X_OK):
            return Path(candidate)
    return None


def _find_staged_python(managed_root: Path) -> Path | None:
    runtime_root = managed_root / "python-runtime"
    if not runtime_root.is_dir():
        return None
    for candidate in sorted(runtime_root.rglob("python3"))[:5]:
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate
    return None


def probe_host(root: Path, managed_root: Path, build_dir: Path) -> dict:
    """Live, value-free probe of everything the matrix rows can need."""
    stages = find_managed_stages(managed_root, root)
    staged_python = _find_staged_python(managed_root)
    prefix_env = os.environ.get(_TEST_ENV_NAMES["prefix"])
    python_root_env = os.environ.get(_TEST_ENV_NAMES["python_root"])
    tests_dir = build_dir / "tests"
    stage_paths = _effective_stage_paths({}, managed_root)
    return {
        "stage_paths": stage_paths,
        "pi_prefix_effective_valid": bool(stage_paths["pi_prefix"] and stage_paths["pi_prefix"].is_dir()),
        "python_root_effective_valid": bool(stage_paths["python_root"] and stage_paths["python_root"].is_dir()),
        "env": {
            "gate": bool(os.environ.get(_TEST_ENV_NAMES["gate"])),
            "language": bool(os.environ.get(_TEST_ENV_NAMES["language"])),
            "real": bool(os.environ.get(_TEST_ENV_NAMES["real"])),
            "evidence": bool(os.environ.get(_TEST_ENV_NAMES["evidence"])),
            "key": bool(os.environ.get(_TEST_ENV_NAMES["key"])),
            "endpoint": bool(os.environ.get(_TEST_ENV_NAMES["endpoint"])),
            "model": bool(os.environ.get(_TEST_ENV_NAMES["model"])),
            "prefix": bool(prefix_env),
            "python_root": bool(python_root_env),
        },
        "prefix_env_valid": bool(prefix_env) and Path(prefix_env).is_dir(),
        "python_root_env_valid": bool(python_root_env) and Path(python_root_env).is_dir(),
        "stages": stages,
        "staged_python": staged_python,
        "tools": {name: _tool(name) for name in ("cmake", "ninja", "git", "bash", "node", "python3", "pwsh")},
        "binaries": {
            "sicnu_geo_rs": _first_executable([build_dir / "sicnu_geo_rs"]),
            "gui_delivery": _first_executable([tests_dir / "test_python_agent_gui_delivery"]),
            "visible_rows": _first_executable([tests_dir / "test_pi_p5_visible_rows"]),
            "surface_mcp_host": _first_executable(
                [os.environ.get("EXP_RS_MCP_BIN", ""), tests_dir / "surface_mcp_host"]),
            "test_agent_tool_host": _first_executable([tests_dir / "test_agent_tool_host"]),
            "test_python_approval_snapshot": _first_executable([tests_dir / "test_python_approval_snapshot"]),
            "test_r27_t03_copilot_gate": _first_executable([tests_dir / "test_r27_t03_copilot_gate"]),
            "test_pi_conversation_runtime": _first_executable([tests_dir / "test_pi_conversation_runtime"]),
            "test_pi_process": _first_executable([tests_dir / "test_pi_process"]),
            "test_python_agent_mvp": _first_executable([build_dir / "test_python_agent_mvp", tests_dir / "test_python_agent_mvp"]),
            "test_python_agent_gui_delivery": _first_executable([tests_dir / "test_python_agent_gui_delivery"]),
            "test_workflow_cancel": _first_executable([tests_dir / "test_workflow_cancel"]),
            "test_native_conversation_runtime": _first_executable([tests_dir / "test_native_conversation_runtime"]),
        },
    }


def _stage_remedy() -> str:
    return "bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)"


def _build_remedy(target: str) -> str:
    return f"cmake --preset linux-dev && cmake --build --preset linux-dev --target {target} -j2"



def _node_product_runner(files: list[str], required_tests: list[str]) -> dict:
    return {"kind": "node-test", "files": files, "required_tests": required_tests,
            "product_node_modules": True}


def _node_bridge_runner(files: list[str], required_tests: list[str]) -> dict:
    return {"kind": "node-test", "files": files, "required_tests": required_tests,
            "product_node_modules": False}


def _cpp_runner(binary: str, test_spec: str, *, needs_python_root: bool = False,
                needs_pi_prefix: bool = False, scan_processes: bool = False) -> dict:
    return {"kind": "cpp-test", "binary": binary, "test_spec": test_spec,
            "needs_python_root": needs_python_root, "needs_pi_prefix": needs_pi_prefix,
            "scan_processes": scan_processes}


def _visible_runner(fact: str) -> dict:
    return {"kind": "visible-fact", "fact": fact}


def _negative(kind: str, summary: str, mutation: str) -> dict:
    return {"kind": kind, "summary": summary, "mutation": mutation}


def partial_row_check_definitions() -> dict:
    """Executable subitem model for the matrix rows still recorded partial.

    Every check names the acceptance-matrix subitem it evidences, the runner
    that produces fresh local evidence, and the negative experiment that keeps
    the evidence non-vacuous. The runners are deliberately small orchestration
    contracts; they do not replace the underlying product/harness assertions.
    """
    controlled_file = "pi/product-runtime/test/controlled-session.test.mjs"
    controlled_loop_test = "Pi SDK runs the host tool loop with an exact controlled loadout and literal user input"
    auth_file = "pi/product-runtime/test/auth-context.test.mjs"
    auth_test = "ModelRuntime uses only the injected auth context and host memory credential"
    return {
        "default_enforcement": [
            {"id": "ambient-provider-env-denied",
             "subitem": "虚假 AWS/ADC/其它 provider 环境不被探测",
             "title": "ambient provider credentials stay unavailable behind the injected AuthContext",
             "runner": _node_product_runner([auth_file], [auth_test]),
             "evidence_level": "本机实跑（Node 套件级，owned HOME bait）",
             "negative": _negative("copy-mutate-node", "remove the injected AuthContext resolvers; ambient OpenAI/ADC bait must become visible and the test must fail", "auth-context-no-injected-resolvers")},
            {"id": "user-pi-auth-not-loaded",
             "subitem": "用户 `.pi` / 认证文件不被加载",
             "title": "bait user auth files never enter requests, authorization or disk state",
             "runner": _node_product_runner([controlled_file], [controlled_loop_test]),
             "evidence_level": "本机实跑（Node 套件级，bait HOME/.pi）",
             "negative": _negative("copy-mutate-node", "restore SDK-default resource loading; bait instructions/auth must leak or the bait extension must run, failing the test", "controlled-default-resource-loader")},
            {"id": "project-extension-not-loaded",
             "subitem": "恶意项目扩展不被加载",
             "title": "bait project extension is not executed and bait project instructions never enter the model payload",
             "runner": _node_product_runner([controlled_file], [controlled_loop_test]),
             "evidence_level": "本机实跑（Node 套件级，bait project extension）",
             "negative": _negative("copy-mutate-node", "restore SDK-default resource loading; the bait extension marker or bait prompt text must appear, failing the test", "controlled-default-resource-loader")},
            {"id": "configured-endpoint-only",
             "subitem": "只访问配置端点",
             "title": "plaintext non-loopback endpoints are refused and fixture fetches stay on the configured loopback origin",
             "runner": _node_product_runner([controlled_file], [
                 "Controlled session rejects non-loopback plaintext credential endpoints before SDK loading",
                 controlled_loop_test]),
             "evidence_level": "本机实跑（Node 套件级，endpoint oracle）",
             "negative": _negative("copy-mutate-node", "drop the plaintext non-loopback endpoint refusal; the endpoint validation test must fail", "controlled-endpoint-validation-removed")},
            {"id": "patch-reverified",
             "subitem": "升级补丁后继续验证",
             "title": "the 1.12.0 patched SDK still honors the product AuthContext and emits no controlled-loadout diagnostics",
             "runner": _node_product_runner([auth_file, controlled_file], [auth_test, controlled_loop_test]),
             "evidence_level": "本机实跑（Node 套件级，SDK 1.12.0 patch red/green）",
             "negative": _negative("copy-mutate-node", "remove the AuthContext patch usage; the auth fixture must fail", "auth-context-no-injected-resolvers")},
        ],
        "host_authority": [
            {"id": "gui-taskrows",
             "subitem": "GUI 自己的任务行出现",
             "title": "the real RsJobPanel shows the Pi-driven python environment/script task rows",
             "runner": _visible_runner("task_rows"),
             "evidence_level": "本机实跑（GUI offscreen harness + facts oracle）",
             "negative": _negative("oracle-mutation", "remove a task row fact from the harness facts JSON; the Python oracle must fail", "visible-facts-drop-taskrow")},
            {"id": "host-parameters-visible",
             "subitem": "参数出现/进入宿主任务",
             "title": "the task detail projection contains the inputs, output and profile parameters of the Pi-driven script task",
             "runner": _visible_runner("task_parameters"),
             "evidence_level": "本机实跑（GUI offscreen harness + facts oracle）",
             "negative": _negative("oracle-mutation", "blank the recorded detail text; the Python oracle must fail", "visible-facts-blank-detail")},
            {"id": "host-progress-visible",
             "subitem": "进度出现",
             "title": "the host task row exposes terminal progress as 100% after observing task updates",
             "runner": _visible_runner("task_progress"),
             "evidence_level": "本机实跑（GUI offscreen harness + facts oracle）",
             "negative": _negative("oracle-mutation", "rewrite the terminal progress fact to zero; the Python oracle must fail", "visible-facts-zero-progress")},
            {"id": "cancel-remains-host",
             "subitem": "取消从宿主权威发出",
             "title": "host cancellation revokes a pending approval instead of executing it",
             "runner": _cpp_runner("test_agent_tool_host", "Host approvals are explicit*"),
             "evidence_level": "本机实跑（C++ host-authority 级）",
             "negative": _negative("embedded-hostile", "the same test drives a stale approval token after cancel; execution would make the binary fail", "host-cancel-stale-token")},
            {"id": "asset-notification",
             "subitem": "资产通知出现",
             "title": "the committed output emits assetAdded and produces the result-card show-on-map notification path",
             "runner": _visible_runner("asset_notification"),
             "evidence_level": "本机实跑（GUI offscreen harness + facts oracle）",
             "negative": _negative("oracle-mutation", "clear the assetAdded fact; the Python oracle must fail", "visible-facts-clear-asset-added")},
            {"id": "no-private-mcp-data-manager",
             "subitem": "不另起私有 `--mcp` DataManager",
             "title": "the Pi backend process tree contains the owned product Node main.mjs and no `--mcp`/surface_mcp_host child",
             "runner": _visible_runner("process_tree"),
             "evidence_level": "本机实跑（Linux /proc process-tree oracle）",
             "negative": _negative("oracle-mutation", "inject a synthetic `--mcp` command into the recorded child list; the Python oracle must fail", "visible-process-inject-mcp")},
        ],
        "mcp_http_network_posture": [
            {"id": "real-entry-posture-e2e",
             "subitem": "真实进程网络形态端到端",
             "title": "the real sicnu_geo_rs --mcp-http process serves scopes, no-restart rotation, "
                      "per-client caps and the origin-flag startup refusal (r48, loopback only)",
             "runner": _node_bridge_runner(
                 ["pi/test/r48_http_network_posture_e2e.test.mjs"],
                 ["real entry: scopes, rotation-without-restart and per-client caps over one server (loopback only)",
                  "real entry: --mcp-http-max-sessions-per-client 1 caps one origin at one session",
                  "real entry: --mcp-http-allowed-origin on the loopback posture refuses at startup"]),
             "evidence_level": "本机实跑（真实 sicnu_geo_rs 进程 + Pi 桥 + raw fetch，loopback）",
             "negative": _negative("embedded-hostile",
                                   "the r48 floors are hostile by construction (wrong-token 401s, "
                                   "out-of-surface tools/call refusals, per-origin 503s); an empty "
                                   "evidence run must be rejected by the parser",
                                   "r48-posture-empty-evidence")},
        ],
        "mcp_http_tls_push": [
            {"id": "real-entry-tls-push-e2e",
             "subitem": "真实进程 TLS + 推送端到端",
             "title": "the real sicnu_geo_rs --mcp-http process serves TLS (--mcp-http-tls-cert/key) "
                      "and the Pi bridge completes real sessions over it: handshake, initialize, "
                      "tools/list, resources/subscribe/unsubscribe, DELETE + re-initialize — the "
                      "notification-delivery leg is covered by the fake-server cases (client) and "
                      "the C++ SSE suite (server); the import-triggered leg is not-executed "
                      "(Task Center headless gap, track EVIDENCE gate 5) (r49, loopback only)",
             "runner": _node_bridge_runner(
                 ["pi/test/r49_http_tls_push.test.mjs"],
                 ["REAL PROCESS over TLS: handshake, initialize, tools/list, subscribe, DELETE, re-initialize",
                  "https + correct CA: initialize and request roundtrip succeed over TLS",
                  "CA file missing: typed HTTP_CA_INVALID and ZERO requests sent",
                  "CA file unparseable: typed HTTP_CA_INVALID",
                  "wrong CA (different self-signed cert): typed failure — no system-trust fallback",
                  "notifications/* arrive over the SSE channel on the stdio dispatch path",
                  "a dropped stream reconnects with backoff and carries Last-Event-ID",
                  "session DELETE closes the SSE channel without a reconnect",
                  "two concurrent sessions receive only their own updates (channel isolation)"]),
             "evidence_level": "本机实跑（真实 sicnu_geo_rs 进程 + Pi 桥 + 自签 TLS 材料，loopback）",
             "negative": _negative("embedded-hostile",
                                   "the r49 floors are hostile by construction (missing/wrong CA "
                                   "typed failures, server-side stream close, post-DELETE "
                                   "reconnect prohibition); an empty evidence run must be "
                                   "rejected by the parser",
                                   "r49-tls-push-empty-evidence")},
        ],
        "mcp_http_headless_execution": [
            {"id": "real-entry-headless-execution-e2e",
             "subitem": "真实进程无头执行端到端",
             "title": "the real sicnu_geo_rs --mcp-http process executes a dispatched algorithm: "
                      "tools/call rs:radiometric_calibration completes to a typed result ≤ 60 s "
                      "with the artifact in the workspace, notifications/resources/updated for the "
                      "artifact uri reaches the subscribed session and resources/read returns the "
                      "artifact bytes (r50, loopback); the remote-form variant binds this host's "
                      "non-loopback address and the bridge connects over https + pinned CA; "
                      "SIGTERM with a task in flight drains and exits 0; stdio status payload shape "
                      "matches HTTP; the documented run_workflow sample "
                      "(data/pipelines/ndvi_smooth.json, step ids added) converges ≤ 30 s; "
                      "read-only tokens are refused typed without creating a task",
             "runner": _node_bridge_runner(
                 ["pi/test/r50_headless_execution_e2e.test.mjs"],
                 ["REAL PROCESS loopback: dispatched algorithm completes, "
                  "notifications/resources/updated arrives, resources/read returns artifact bytes",
                  "REAL PROCESS remote form: non-loopback https + pinned CA serves the same execution leg",
                  "REAL PROCESS: SIGTERM with a task in flight runs the drain chain and exits 0 bounded",
                  "the documented run_workflow sample (ndvi_smooth.json) converges headless within 30 s",
                  "read-only token: execute_algorithm is a typed refusal and the session stays alive"]),
             "evidence_level": "本机实跑（真实 sicnu_geo_rs 进程 + Pi 桥 + 自签 TLS 材料，回环与本机非回环地址）",
             "negative": _negative("embedded-hostile",
                                   "the r50 floors are hostile by construction (read-only token "
                                   "refusal, wrong-CA typed failure, non-loopback plaintext "
                                   "refusal); an empty evidence run must be rejected by the parser",
                                   "r50-headless-execution-empty-evidence")},
        ],
        "approval": [
            {"id": "approved-single-call-delivery",
             "subitem": "明确批准的单调用保留交付路径",
             "title": "one explicit approval executes exactly once and cannot be reused",
             "runner": _cpp_runner("test_agent_tool_host", "Host approvals are explicit*"),
             "evidence_level": "本机实跑（C++ host-authority 级）",
             "negative": _negative("embedded-hostile", "the same test reuses the approval token and must keep execution count at one", "approval-token-reuse")},
            {"id": "script-change-refused",
             "subitem": "脚本变化不执行",
             "title": "editing an approved script file invalidates the approval identity before execution",
             "runner": _cpp_runner("test_python_approval_snapshot", "Python approval freezes real script bytes and refuses subsequent file edits", needs_python_root=True),
             "evidence_level": "本机实跑（C++ approval snapshot integration）",
             "negative": _negative("embedded-hostile", "the test itself edits the approved file; any execution or accepted recheck fails the binary", "approval-script-file-edit")},
            {"id": "parameter-change-refused",
             "subitem": "参数变化不执行",
             "title": "execution arguments are frozen into the approval snapshot and stale identities refuse before source execution",
             "runner": _cpp_runner("test_python_approval_snapshot", "Python script rejects a stale environment before executing any source", needs_python_root=True),
             "evidence_level": "本机实跑（C++ approval snapshot integration）",
             "negative": _negative("embedded-hostile", "the test supplies a wrong environment identity and a marker-writing script; the marker must never appear", "approval-stale-environment-marker")},
            {"id": "directory-change-refused",
             "subitem": "目录变化不执行",
             "title": "changing the managed environment location invalidates prepare approval before creating anything",
             "runner": _cpp_runner("test_python_approval_snapshot", "Python prepare approval binds bootstrap identity without installing", needs_python_root=True),
             "evidence_level": "本机实跑（C++ approval snapshot integration）",
             "negative": _negative("embedded-hostile", "the test rebinds the same approval to a different directory; recheck must fail and no root may be created", "approval-directory-rebind")},
            {"id": "forged-authorization-refused",
             "subitem": "伪造授权不执行",
             "title": "stale or foreign approval tokens cannot execute host work",
             "runner": _cpp_runner("test_agent_tool_host", "Project invalidation revokes approval and requires an idle context rebind"),
             "evidence_level": "本机实跑（C++ host-authority 级）",
             "negative": _negative("embedded-hostile", "the test presents stale cross-project tokens; any execution fails the binary", "approval-stale-cross-project-token")},
            {"id": "unknown-tool-refused",
             "subitem": "未知工具不执行",
             "title": "the controlled product loadout refuses Pi's unregistered built-in writer instead of submitting host work",
             "runner": _node_product_runner([controlled_file], ["A model cannot activate Pi's excluded built-in file writer"]),
             "evidence_level": "本机实跑（Node 套件级）",
             "negative": _negative("copy-mutate-node", "remove the excluded-tool loadout; the write tool would execute and create the forbidden file, failing the test", "controlled-excluded-tools-removed")},
            {"id": "path-escape-refused",
             "subitem": "路径越界不执行",
             "title": "a script path outside the workspace is refused before being read",
             "runner": _cpp_runner("test_python_approval_snapshot", "Python approval gates script reads by the workspace"),
             "evidence_level": "本机实跑（C++ approval snapshot 级）",
             "negative": _negative("embedded-hostile", "the test uses an outside-workspace private.py bait; reading it would fail the expected fixed refusal", "approval-outside-workspace-script")},
            {"id": "remote-refusal-contained",
             "subitem": "remote 拒绝不执行",
             "title": "single copilot calls are contained and remote-denied by default",
             "runner": _cpp_runner("test_r27_t03_copilot_gate", "copilot single calls are contained and remote-denied (#1763)"),
             "evidence_level": "本机实跑（C++ copilot gate 级）",
             "negative": _negative("embedded-hostile", "the test is the remote-denied hostile path; a network execution would fail the binary", "copilot-remote-denied")},
            {"id": "schema-drift-refused",
             "subitem": "schema 漂移不执行",
             "title": "the host refuses stale tool catalog schemas and schema drift is surfaced by the external bridge",
             "runner": {"kind": "compound", "runners": [
                 _cpp_runner("test_agent_tool_host", "Host rejects a provider-name collision and refuses stale schemas"),
                 _node_bridge_runner(["pi/test/r29_t03_schema_drift.test.mjs"], ["schema-only change is detected as `changed` after a crash respawn"])]},
             "evidence_level": "本机实跑（C++ host catalog + Node bridge drift）",
             "negative": _negative("embedded-hostile", "both underlying suites intentionally drift schemas; accepting the stale schema would fail them", "schema-drift-host-and-bridge")},
        ],
        "cancel_fault": [
            {"id": "model-stream-cancel",
             "subitem": "模型流取消/不重放",
             "title": "aborting a streaming Pi model response settles aborted and closes the stream",
             "runner": _node_product_runner([controlled_file], ["Pi abort stops a streaming model response and settles aborted"]),
             "evidence_level": "本机实跑（Node 套件级）",
             "negative": _negative("embedded-hostile", "the fixture keeps streaming until aborted; a late non-aborted settle fails the test", "controlled-stream-abort")},
            {"id": "pending-approval-cancel",
             "subitem": "待审批取消",
             "title": "cancelling a run revokes its pending approval token before execution",
             "runner": _cpp_runner("test_agent_tool_host", "Host approvals are explicit*"),
             "evidence_level": "本机实跑（C++ host-authority 级）",
             "negative": _negative("embedded-hostile", "the stale token is approved after cancellation; execution would fail the binary", "host-cancel-stale-token")},
            {"id": "environment-prepare-cancel",
             "subitem": "环境准备取消",
             "title": "Pi conversation preparation cancellation settles without late readiness or prompt replay",
             "runner": _cpp_runner("test_pi_conversation_runtime", "Pi conversation requires an absolute installation and cancels preparation"),
             "evidence_level": "本机实跑（C++ Pi conversation 级）",
             "negative": _negative("embedded-hostile", "the test cancels before verified startup; any late ready or accepted prompt fails the binary", "pi-prepare-cancel-late-ready")},
            {"id": "python-long-running-cancel",
             "subitem": "Python 长任务取消",
             "title": "an already running Python script is cancelled without publishing its staged raster",
             "runner": _cpp_runner("test_python_agent_mvp", "Python agent cancels an already running script without publishing its staged raster", needs_python_root=True, scan_processes=True),
             "evidence_level": "本机实跑（C++ managed-Python integration）",
             "negative": _negative("embedded-hostile", "the script writes a real staged raster then loops forever; publication or survival after cancel fails the binary", "python-long-running-cancel-oracle")},
            {"id": "workflow-cancel",
             "subitem": "工作流取消",
             "title": "workflow cancellation reaches the running step and lands in the terminal canceled state",
             "runner": _cpp_runner("test_workflow_cancel", "cancelRun reaches a running step and lands Canceled with the prefix committed"),
             "evidence_level": "本机实跑（C++ workflow host 级）",
             "negative": _negative("embedded-hostile", "the workflow step is deliberately long-running; failure to propagate cancel leaves it non-terminal and fails the binary", "workflow-cancel-running-step")},
            {"id": "node-close-no-replay",
             "subitem": "Node 崩溃/宿主退出",
             "title": "Pi process destruction and close-during-start are bounded and cannot replay late readiness",
             "runner": {"kind": "compound", "runners": [
                 _cpp_runner("test_pi_process", "Pi process deadlines and destruction bound session cleanup"),
                 _cpp_runner("test_pi_process", "Pi process close in the Starting window completes cleanly with or without the late ready")]},
             "evidence_level": "本机实跑（C++ Pi process lifecycle）",
             "negative": _negative("embedded-hostile", "the suites inject close/destroy and late-ready races; replay or deadline escape fails the binary", "pi-process-close-late-ready")},
            {"id": "terminal-no-replay",
             "subitem": "原生终态与不重放 oracle",
             "title": "native cancellation settles explicitly and a late tool result cannot replay into a new run",
             "runner": _cpp_runner("test_native_conversation_runtime", "Native cancellation settles explicitly and a late tool result cannot replay into a new run"),
             "evidence_level": "本机实跑（C++ native runtime 级）",
             "negative": _negative("embedded-hostile", "the test replays a late tool result into a replacement run; acceptance would fail the binary", "native-late-tool-replay")},
            {"id": "staging-orphan-oracle",
             "subitem": "未发布 staging / 无孤儿进程 oracle",
             "title": "the cancelled Python staging directory disappears and no output asset is published",
             "runner": _cpp_runner("test_python_agent_mvp", "Python agent cancels an already running script without publishing its staged raster", needs_python_root=True, scan_processes=True),
             "evidence_level": "本机实跑（C++ managed-Python integration）",
             "negative": _negative("embedded-hostile", "the test asserts the staging directory and output asset are both absent after the worker join", "python-cancel-staging-orphan")},
        ],
        "regression": [
            {"id": "native-backend-regression",
             "subitem": "原生对话后端保持通过",
             "title": "native runtime cancellation/replay and wire contracts stay green",
             "runner": _cpp_runner("test_native_conversation_runtime", "Native cancellation settles explicitly and a late tool result cannot replay into a new run"),
             "evidence_level": "本机实跑（C++ native runtime 级）",
             "negative": _negative("embedded-hostile", "the late-result replay attack is embedded in the test", "native-late-tool-replay")},
            {"id": "bridge-surface-no-drift",
             "subitem": "外部 Pi bridge surface/no-drift",
             "title": "surface snapshot and no-drift bridge suites stay green",
             "runner": {"kind": "compound", "runners": [
                 _node_bridge_runner(["pi/test/surface_snapshot.test.mjs"], []),
                 _node_bridge_runner(["pi/test/no_drift.test.mjs"], [])]},
             "evidence_level": "本机实跑（Node bridge 套件级）",
             "negative": _negative("copy-mutate-node", "mutating the copied surface snapshot or bridge drift fixture makes the copied suite fail", "bridge-surface-or-drift-mutation")},
            {"id": "bridge-wait-fresh",
             "subitem": "外部 Pi bridge wait 测试",
             "title": "wait semantics are re-run freshly in this acceptance lane",
             "runner": _node_bridge_runner(["pi/test/r30_t05_wait_semantics.test.mjs"], [
                 "terminal poll returns the final envelope with details",
                 "abort during the sleep window rejects promptly and cancels once"]),
             "evidence_level": "本机实跑（Node bridge 套件级）",
             "negative": _negative("copy-mutate-node", "removing the wait abort check in a copied shell makes the copied wait suite fail", "bridge-wait-abort-check-removed")},
            {"id": "bridge-cancel-fresh",
             "subitem": "外部 Pi bridge cancel 测试",
             "title": "request timeout cancellation is re-run freshly in this acceptance lane",
             "runner": _node_bridge_runner(["pi/test/r18_c_timeout_cancels_server_side.test.mjs"], [
                 "a request timeout fires notifications/cancelled server-side"]),
             "evidence_level": "本机实跑（Node bridge 套件级）",
             "negative": _negative("copy-mutate-node", "dropping notifications/cancelled in a copied bridge makes the copied timeout test fail", "bridge-timeout-cancel-removed")},
            {"id": "python-gui-delivery",
             "subitem": "原有 Python GUI 交付",
             "title": "approved Python GUI delivery remains green through the product Pi backend",
             "runner": _cpp_runner("test_python_agent_gui_delivery", "Approved Python GUI calls deliver*", needs_python_root=True, needs_pi_prefix=True),
             "evidence_level": "本机实跑（GUI offscreen four-way 级）",
             "negative": _negative("embedded-hostile", "the harness compares the fixed NDVI oracle and asset identity; a blank/wrong delivery fails it", "gui-delivery-oracle")},
            {"id": "language-startup",
             "subitem": "语言启动测试",
             "title": "the visible-row harness starts in English and Chinese and validates localized task/error surfaces",
             "runner": _visible_runner("language_startup"),
             "evidence_level": "本机实跑（GUI offscreen harness + facts oracle）",
             "negative": _negative("oracle-mutation", "remove the bilingual facts for one language; the Python oracle must fail", "visible-facts-drop-language")},
        ],
    }


# ---------------------------------------------------------------------------
# Row-check execution engine (--row). The matrix JSON remains backwards
# compatible: checks[] is additive and every entry carries its own evidence
# anchor. A row-check run writes two artifact classes:
#   build-logs/pi-acceptance/rows/<row>.json          (row report)
#   build-logs/pi-acceptance/row-check-results.json   (merge cache for preflight)
# Console output is evidence-filtered: fixed test summaries, never prompt or
# model text; repository/home paths are de-identified before hitting disk.
# ---------------------------------------------------------------------------

ROW_REPORT_SCHEMA = "sicnu.pi-acceptance-row/1"
ROW_RESULTS_SCHEMA = "sicnu.pi-acceptance-row-results/1"
ROW_RESULTS_REL = Path("build-logs/pi-acceptance/row-check-results.json")
ROW_REPORT_DIR_REL = Path("build-logs/pi-acceptance/rows")
CHECK_TIMEOUT_S = 900


def _ensure_redactions() -> None:
    global REDACTIONS
    if not REDACTIONS:
        REDACTIONS = build_redactions()


def _write_artifact(path: Path, text: str, repo_root: Path) -> None:
    _ensure_redactions()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(deidentify_paths(scrub(text), repo_root), encoding="utf-8")


def _artifact_anchor(path: Path, repo_root: Path) -> str:
    try:
        return str(path.relative_to(repo_root))
    except ValueError:
        return str(path)


def _default_pi_prefix(managed_root: Path) -> Path | None:
    candidate = managed_root / "pi-install"
    required = (
        candidate / "share/sicnu-geo-rs/pi-runtime.json",
        candidate / "share/sicnu-geo-rs/pi-product.json",
        candidate / "libexec/sicnu-geo-rs/node",
        candidate / "libexec/sicnu-geo-rs/pi-agent",
        candidate / "libexec/sicnu-geo-rs/pi-product",
    )
    return candidate if all(path.exists() for path in required) else None


def _default_python_root(managed_root: Path) -> Path | None:
    candidate = managed_root / "managed-env"
    if candidate.is_dir() and any(candidate.glob("geospatial-v1-py312-*")):
        return candidate
    return None


def _effective_stage_paths(host: dict, managed_root: Path) -> dict:
    """Environment-first stage paths, with the prepared build-managed defaults.

    An explicitly set but bogus environment value must never fall back to the
    default stage (that would make presence-only look usable). When the variable
    is absent, the row runner may use the repository-local prepared stages.
    """
    prefix_env = os.environ.get(_TEST_ENV_NAMES["prefix"])
    python_env = os.environ.get(_TEST_ENV_NAMES["python_root"])
    default_prefix = _default_pi_prefix(managed_root)
    default_python = _default_python_root(managed_root)
    prefix = Path(prefix_env) if prefix_env else default_prefix
    python_root = Path(python_env) if python_env else default_python
    return {
        "pi_prefix": prefix,
        "pi_prefix_source": "env" if prefix_env else ("stage-default" if default_prefix else None),
        "python_root": python_root,
        "python_root_source": "env" if python_env else ("stage-default" if default_python else None),
        "python_executable": host.get("staged_python"),
    }


def _subprocess_env(node: Path | None = None) -> dict:
    """Small environment for evidence subprocesses (no credential inheritance)."""
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": os.environ.get("HOME", tempfile.gettempdir()),
        "TMPDIR": os.environ.get("TMPDIR", tempfile.gettempdir()),
        "TMP": os.environ.get("TMP", tempfile.gettempdir()),
        "TEMP": os.environ.get("TEMP", tempfile.gettempdir()),
        "LANG": os.environ.get("LANG", "C.UTF-8"),
        "LC_ALL": os.environ.get("LC_ALL", "C.UTF-8"),
        "QT_QPA_PLATFORM": "offscreen",
    }
    for name in ("SystemRoot", "WINDIR", "COMSPEC"):
        if os.environ.get(name):
            env[name] = os.environ[name]
    if node is not None:
        env["PATH"] = str(node.parent) + os.pathsep + env["PATH"]
    return env


def _run_capture(command: list[str], *, env: dict, cwd: Path, timeout_s: int,
                 log_path: Path, repo_root: Path, scan_processes: bool = False) -> dict:
    started = time.monotonic()
    timed_out = False
    scan = {"supported": False, "orphan_count": 0, "orphans": [], "descendant_count": 0}
    if scan_processes:
        seen_descendants: dict[int, str] = {}
        with tempfile.TemporaryFile(mode="w+", encoding="utf-8", errors="replace") as output_file:
            proc = subprocess.Popen(command, cwd=str(cwd), env=env, stdout=output_file,
                                    stderr=subprocess.STDOUT, text=True,
                                    start_new_session=(os.name != "nt"))
            while proc.poll() is None:
                if sys.platform == "linux":
                    scan["supported"] = True
                    seen_descendants.update(_descendants(proc.pid))
                if time.monotonic() - started > timeout_s:
                    timed_out = True
                    try:
                        if os.name != "nt":
                            os.killpg(proc.pid, 15)
                        else:
                            proc.terminate()
                    except OSError:
                        pass
                    break
                time.sleep(0.25)
            try:
                exit_code = proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                proc.kill()
                exit_code = proc.wait(timeout=15)
            if sys.platform == "linux":
                seen_descendants.update(_descendants(proc.pid))
            output_file.seek(0)
            output = output_file.read()
        if timed_out:
            exit_code = None
        if scan["supported"]:
            time.sleep(0.5)
            orphans = []
            for pid, command_text in seen_descendants.items():
                current = _pid_command(pid)
                if current and current == command_text:
                    orphans.append({"pid": pid, "command": command_text[:240]})
            scan.update({"orphan_count": len(orphans), "orphans": orphans,
                         "descendant_count": len(seen_descendants)})
    else:
        try:
            completed = subprocess.run(command, cwd=str(cwd), env=env, capture_output=True,
                                       text=True, encoding="utf-8", errors="replace",
                                       timeout=timeout_s)
            output = (completed.stdout or "") + (completed.stderr or "")
            exit_code = completed.returncode
        except subprocess.TimeoutExpired as error:
            output = (error.stdout or "") + (error.stderr or "")
            if isinstance(output, bytes):
                output = output.decode("utf-8", "replace")
            exit_code = None
            timed_out = True
    duration_s = round(time.monotonic() - started, 3)
    _write_artifact(log_path, output[-262144:], repo_root)
    return {"exit_code": exit_code, "timed_out": timed_out, "duration_s": duration_s,
            "output": output, "log_anchor": _artifact_anchor(log_path, repo_root),
            "process_scan": scan}


def _node_test_names(output: str) -> tuple[list[str], dict]:
    passed = []
    counts = {"pass": 0, "fail": 0, "cancelled": 0, "skipped": 0}
    for line in output.splitlines():
        if line.startswith("✔ "):
            name = re.sub(r"\s+\(\d+(?:\.\d+)?ms\)$", "", line[2:].strip())
            passed.append(name)
        for key in counts:
            match = re.match(rf"^ℹ {key} (\d+)", line)
            if match:
                counts[key] = int(match.group(1))
    return passed, counts


def _execute_node_test(runner: dict, context: dict, check_id: str) -> dict:
    host = context["host"]
    stages = host["stages"]
    files = [Path(relative) if Path(relative).is_absolute() else context["repo_root"] / relative
             for relative in runner["files"]]
    missing = []
    for file in files:
        if not file.is_file():
            missing.append(f"missing test file {file.name}")
    node = None
    if runner.get("product_node_modules"):
        if not stages:
            missing.append("prepared pi-sdk stage (staged node + node_modules)")
        else:
            node = stages["node"]
    elif stages:
        node = stages["node"]
    elif host["tools"].get("node"):
        node = Path(host["tools"]["node"])
    if node is None or not node.is_file() or not os.access(node, os.X_OK):
        missing.append("executable Node runtime")
    if missing:
        return {"status": "not-executed", "detail": "; ".join(missing),
                "evidence_anchor": "row prerequisite probe"}
    log_path = context["artifact_dir"] / f"{context['row']}-{check_id}-node.log"
    env = _subprocess_env(node)
    if runner.get("product_node_modules"):
        env["SICNU_TEST_PI_NODE_MODULES"] = str(stages["node_modules"])
        env["PI_OFFLINE"] = "1"
    command = [str(node), "--test", "--test-concurrency=1", *(str(file) for file in files)]
    outcome = _run_capture(command, env=env, cwd=context["repo_root"],
                           timeout_s=runner.get("timeout_s", CHECK_TIMEOUT_S),
                           log_path=log_path, repo_root=context["repo_root"])
    passed_names, counts = _node_test_names(outcome["output"])
    required = runner.get("required_tests") or []
    missing_tests = [name for name in required if name not in passed_names]
    detail = (f"node exit={outcome['exit_code']} pass={counts['pass']} fail={counts['fail']} "
              f"cancelled={counts['cancelled']} skipped={counts['skipped']}")
    if outcome["timed_out"]:
        status = "failed"
        detail += "; timed out"
    elif outcome["exit_code"] != 0 or counts["fail"] or counts["cancelled"]:
        status = "failed"
    elif counts["pass"] == 0 or missing_tests:
        status = "failed"
        if missing_tests:
            detail += "; required test(s) not observed passing: " + ", ".join(missing_tests)
    else:
        status = "passed"
    return {"status": status, "detail": detail,
            "exit_code": outcome["exit_code"], "duration_s": outcome["duration_s"],
            "evidence_anchor": outcome["log_anchor"]}


def _catch2_evidence_status(output: str, exit_code: int | None, timed_out: bool) -> tuple[str, str]:
    if timed_out:
        return "failed", "timed out"
    if "No tests ran" in output:
        return "failed", "filter matched no tests"
    if "SKIPPED:" in output or re.search(r"test cases:\s*\d+\s*\|\s*\d+ skipped", output):
        return "not-executed", "test binary skipped its required prerequisite"
    if exit_code != 0:
        return "failed", f"exit {exit_code}"
    if "All tests passed" in output or re.search(r"^assertions?:\s*\d+", output, re.MULTILINE):
        return "passed", "Catch2 exit 0 with executed assertions"
    return "failed", "no executed-assertion summary recognized"


def _execute_cpp_test(runner: dict, context: dict, check_id: str) -> dict:
    host = context["host"]
    binary = host["binaries"].get(runner["binary"])
    missing = []
    if binary is None:
        missing.append(f"test binary {runner['binary']} ({_build_remedy(runner['binary'])})")
    stage_paths = _effective_stage_paths(host, context["managed_root"])
    if runner.get("needs_python_root") and not stage_paths["python_root"]:
        missing.append("prepared managed Python root (SICNU_TEST_PYTHON_ENV_ROOT or build-managed/managed-env)")
    if runner.get("needs_pi_prefix") and not stage_paths["pi_prefix"]:
        missing.append("verified Pi product install prefix (SICNU_TEST_PI_PRODUCT_PREFIX or build-managed/pi-install)")
    if missing:
        return {"status": "not-executed", "detail": "; ".join(missing),
                "evidence_anchor": "row prerequisite probe"}
    log_path = context["artifact_dir"] / f"{context['row']}-{check_id}-{runner['binary']}.log"
    env = _subprocess_env()
    if stage_paths["python_root"]:
        env["SICNU_TEST_PYTHON_ENV_ROOT"] = str(stage_paths["python_root"])
    if stage_paths.get("python_executable"):
        env["SICNU_PYTHON_EXECUTABLE"] = str(stage_paths["python_executable"])
        env["PYTHONDONTWRITEBYTECODE"] = "1"
    if stage_paths["pi_prefix"]:
        env["SICNU_TEST_PI_PRODUCT_PREFIX"] = str(stage_paths["pi_prefix"])
        env["SICNU_TEST_REQUIRE_PI"] = "1"
    if host.get("stages") and host["stages"].get("node"):
        env["SICNU_TEST_PI_NODE"] = str(host["stages"]["node"])
    command = [str(binary), runner["test_spec"]]
    outcome = _run_capture(command, env=env, cwd=context["repo_root"],
                           timeout_s=runner.get("timeout_s", CHECK_TIMEOUT_S),
                           log_path=log_path, repo_root=context["repo_root"],
                           scan_processes=runner.get("scan_processes", False))
    status, reason = _catch2_evidence_status(outcome["output"], outcome["exit_code"], outcome["timed_out"])
    if runner.get("scan_processes"):
        scan = outcome["process_scan"]
        if not scan["supported"]:
            status = "not-executed"
            reason += "; process-orphan oracle unsupported on this host"
        elif scan["orphan_count"]:
            status = "failed"
            reason += f"; {scan['orphan_count']} descendant process(es) survived test exit"
        else:
            reason += f"; process oracle saw {scan['descendant_count']} descendant(s), no survivors"
    return {"status": status, "detail": reason,
            "exit_code": outcome["exit_code"], "duration_s": outcome["duration_s"],
            "evidence_anchor": outcome["log_anchor"]}


def _linux_process_table() -> dict[int, tuple[int, str]]:
    if sys.platform != "linux":
        return {}
    completed = subprocess.run(["ps", "-eo", "pid=,ppid=,args="], capture_output=True,
                               text=True, encoding="utf-8", errors="replace", timeout=10)
    table: dict[int, tuple[int, str]] = {}
    for line in completed.stdout.splitlines():
        parts = line.strip().split(None, 2)
        if len(parts) != 3:
            continue
        try:
            table[int(parts[0])] = (int(parts[1]), parts[2])
        except ValueError:
            continue
    return table


def _descendants(root_pid: int) -> dict[int, str]:
    table = _linux_process_table()
    children: dict[int, list[int]] = {}
    for pid, (ppid, _command) in table.items():
        children.setdefault(ppid, []).append(pid)
    result: dict[int, str] = {}
    frontier = list(children.get(root_pid, ()))
    while frontier and len(result) < 512:
        pid = frontier.pop(0)
        if pid in result or pid not in table:
            continue
        result[pid] = table[pid][1]
        frontier.extend(children.get(pid, ()))
    return result


def _pid_command(pid: int) -> str | None:
    try:
        raw = (Path("/proc") / str(pid) / "cmdline").read_bytes()
    except OSError:
        return None
    if not raw:
        return None
    return raw.replace(b"\0", b" ").decode("utf-8", "replace").strip()


def _run_visible_phase(binary: Path, language: str, project_file: Path, evidence_dir: Path,
                       stage_paths: dict, log_path: Path, repo_root: Path, phase_name: str,
                       timeout_s: int = 720) -> dict:
    env = {
        "PATH": "/usr/bin:/bin",
        "HOME": str(project_file.parent / "home"),
        "TMPDIR": tempfile.gettempdir(),
        "TMP": tempfile.gettempdir(),
        "TEMP": tempfile.gettempdir(),
        "QT_QPA_PLATFORM": "offscreen",
        "SICNU_TEST_PYTHON_ENV_ROOT": str(stage_paths["python_root"]),
        "SICNU_PYTHON_EXECUTABLE": str(stage_paths["python_executable"]),
        "PYTHONDONTWRITEBYTECODE": "1",
        "SICNU_TEST_PI_PRODUCT_PREFIX": str(stage_paths["pi_prefix"]),
        "SICNU_PI_P5_VISIBLE_PHASE": phase_name,
        "SICNU_PI_P5_VISIBLE_PROJECT": str(project_file),
        "SICNU_PI_P5_VISIBLE_EVIDENCE": str(evidence_dir),
        "SICNU_PI_P5_VISIBLE_LANG": language,
        "SICNU_PI_P5_VISIBLE_REQUIRE": "1",
    }
    (project_file.parent / "home").mkdir(parents=True, exist_ok=True)
    raw_log = evidence_dir / f"visible-{language}-{phase_name}-raw.log"
    started = time.monotonic()
    seen_descendants: dict[int, str] = {}
    timed_out = False
    with raw_log.open("w", encoding="utf-8", errors="replace") as output_file:
        proc = subprocess.Popen([str(binary), "Visible P5 rows deliver*"], cwd=str(repo_root), env=env,
                                stdout=output_file, stderr=subprocess.STDOUT, text=True,
                                start_new_session=(os.name != "nt"))
        while proc.poll() is None:
            if sys.platform == "linux":
                seen_descendants.update(_descendants(proc.pid))
            if time.monotonic() - started > timeout_s:
                timed_out = True
                try:
                    if os.name != "nt":
                        os.killpg(proc.pid, 15)
                    else:
                        proc.terminate()
                except OSError:
                    pass
                break
            time.sleep(0.5)
        try:
            exit_code = proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            proc.kill()
            exit_code = proc.wait(timeout=15)
    if sys.platform == "linux":
        seen_descendants.update(_descendants(proc.pid))
    duration_s = round(time.monotonic() - started, 3)
    output = raw_log.read_text(encoding="utf-8", errors="replace") if raw_log.exists() else ""
    summary_lines = [line for line in output.splitlines()
                     if re.match(r"^(Filters:|Randomness seeded|All tests passed|No tests ran|test cases:|assertions?:|={5,})", line)]
    failure_lines = [line for line in output.splitlines() if "FAILED" in line or "SKIPPED:" in line]
    _write_artifact(log_path, "\n".join((summary_lines + failure_lines)[-120:]) + "\n", repo_root)
    raw_log.unlink(missing_ok=True)
    orphan_pids = []
    if sys.platform == "linux":
        time.sleep(1.0)
        for pid, command in seen_descendants.items():
            current = _pid_command(pid)
            if current and current == command:
                orphan_pids.append({"pid": pid, "command": command[:240]})
    return {"language": language, "phase": phase_name, "exit_code": exit_code,
            "timed_out": timed_out, "duration_s": duration_s,
            "log_anchor": _artifact_anchor(log_path, repo_root),
            "descendants": sorted(seen_descendants.values()), "orphans": orphan_pids}


def _png_metrics(path: Path) -> dict:
    try:
        from PIL import Image
    except ImportError as error:
        raise RuntimeError("Pillow is required for visible screenshot content validation") from error
    with Image.open(path) as image:
        rgb = image.convert("RGB")
        colors = rgb.getcolors(maxcolors=rgb.width * rgb.height + 1)
        extrema = rgb.getextrema()
        return {"bytes": path.stat().st_size,
                "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
                "width": rgb.width, "height": rgb.height,
                "color_count": len(colors) if colors is not None else None,
                "extrema": extrema}


def _validate_visible_screenshots(evidence_dir: Path, languages: list[str]) -> tuple[bool, list[str], dict]:
    problems = []
    metrics = {}
    expected = [f"visible-{language}-{shot}.png" for language in languages
                for shot in ("job-titles", "show-on-map", "error-dialog", "reopened")]
    for name in expected:
        path = evidence_dir / name
        if not path.is_file():
            problems.append(f"missing screenshot {name}")
            continue
        try:
            item = _png_metrics(path)
        except Exception as error:
            problems.append(f"unreadable screenshot {name}: {type(error).__name__}")
            continue
        metrics[name] = item
        channels_flat = all(low == high for low, high in item["extrema"])
        if item["bytes"] < 1000 or channels_flat or (item["color_count"] is not None and item["color_count"] <= 2):
            problems.append(f"blank-or-degenerate screenshot {name}")
    by_hash: dict[str, list[str]] = {}
    for name, item in metrics.items():
        by_hash.setdefault(item["sha256"], []).append(name)
    for digest, names in sorted(by_hash.items()):
        # show-on-map and reopened may legitimately paint the same raster
        # pixels; they are separate phase oracles. A duplicate inside the
        # deliver-phase widget/dialog evidence, or all four shots collapsing
        # to one image, is the copy/paste evidence failure mode.
        deliver_duplicate = [name for name in names if not name.endswith("-reopened.png")]
        if len(deliver_duplicate) > 1:
            problems.append("duplicate screenshot content: " + ", ".join(sorted(deliver_duplicate)))
    if len(by_hash) == 1 and len(metrics) > 1:
        problems.append("all visible screenshots have identical content")
    return not problems, problems, metrics


def _run_visible_suite(context: dict) -> dict:
    cache_key = "visible-suite:" + ",".join(context["visible_languages"])
    if cache_key in context["runner_cache"]:
        return context["runner_cache"][cache_key]
    host = context["host"]
    binary = host["binaries"].get("visible_rows")
    stage_paths = _effective_stage_paths(host, context["managed_root"])
    missing = []
    if binary is None:
        missing.append(f"test binary test_pi_p5_visible_rows ({_build_remedy('test_pi_p5_visible_rows')})")
    if not stage_paths["pi_prefix"]:
        missing.append("verified Pi product install prefix")
    if not stage_paths["python_root"]:
        missing.append("prepared managed Python root")
    if missing:
        result = {"status": "not-executed", "detail": "; ".join(missing), "facts": {},
                  "evidence_anchor": "row prerequisite probe"}
        context["runner_cache"][cache_key] = result
        return result

    artifact_root = context["artifact_dir"] / f"visible-suite-{context['row']}"
    if artifact_root.exists():
        shutil.rmtree(artifact_root)
    artifact_root.mkdir(parents=True, exist_ok=True)
    workspace = Path(tempfile.mkdtemp(prefix="pi-visible-row-"))
    project_root = workspace / "visible project 验收"
    project_root.mkdir(parents=True, exist_ok=True)
    phases = []
    facts = {}
    screenshot_metrics = {}
    problems = []
    try:
        for language in context["visible_languages"]:
            project_file = project_root / f"visible-delivery-{language}.qgs"
            phase_evidence = workspace / f"evidence-{language}"
            phase_evidence.mkdir(parents=True, exist_ok=True)
            for phase_name in ("deliver", "reopen"):
                log_path = artifact_root / f"visible-{language}-{phase_name}-summary.log"
                phase = _run_visible_phase(binary, language, project_file, phase_evidence,
                                           stage_paths, log_path, context["repo_root"], phase_name)
                phases.append(phase)
                if phase["timed_out"] or phase["exit_code"] != 0:
                    problems.append(f"visible {phase_name} ({language}) exit={phase['exit_code']} timed_out={phase['timed_out']}")
                    # A failed deliver cannot produce a meaningful reopen; still
                    # validate whatever evidence exists below, but do not spend
                    # another 12 minutes waiting for the second process.
                    if phase_name == "deliver":
                        break
            for artifact in phase_evidence.iterdir():
                if artifact.is_file() and artifact.suffix in (".png", ".json"):
                    shutil.copy2(artifact, artifact_root / artifact.name)
            facts_path = artifact_root / f"visible-facts-{language}.json"
            if facts_path.is_file():
                try:
                    facts[language] = json.loads(facts_path.read_text(encoding="utf-8"))
                except json.JSONDecodeError:
                    problems.append(f"invalid facts JSON for {language}")
            else:
                problems.append(f"missing facts JSON for {language}")
            valid, shot_problems, metrics = _validate_visible_screenshots(artifact_root, [language])
            screenshot_metrics.update(metrics)
            problems.extend(shot_problems)
        descendants = sorted({command for phase in phases for command in phase["descendants"]})
        orphans = [item for phase in phases for item in phase["orphans"]]
        process_scan = {
            "supported": sys.platform == "linux",
            "main_mjs_seen": any("pi-product" in command and "main.mjs" in command for command in descendants),
            "forbidden_mcp_count": sum(1 for command in descendants if "--mcp" in command or "surface_mcp_host" in command),
            "descendant_count": len(descendants),
            # Command lines are evidence for the process-shape oracle (product
            # main.mjs present, no private --mcp child). They are not secrets:
            # credential values are environment-only and never passed as argv.
            "descendants": [command[:240] for command in descendants[:32]],
            "orphan_count": len(orphans),
            "orphans": orphans,
        }
        suite_result = {"schema": "sicnu.pi-visible-suite/1", "phases": [
            {key: value for key, value in phase.items() if key != "descendants"} for phase in phases],
            "process_scan": process_scan, "screenshot_metrics": screenshot_metrics,
            "problems": problems}
        suite_path = artifact_root / "suite-result.json"
        _write_artifact(suite_path, json.dumps(suite_result, indent=2, ensure_ascii=False) + "\n", context["repo_root"])
        status = "passed" if not problems else "failed"
        detail = "; ".join(problems) if problems else "visible harness exit 0, screenshots/content oracle and facts present"
        result = {"status": status, "detail": detail, "facts": facts,
                  "process_scan": process_scan, "evidence_anchor": _artifact_anchor(suite_path, context["repo_root"]),
                  "duration_s": round(sum(phase["duration_s"] for phase in phases), 3)}
    finally:
        shutil.rmtree(workspace, ignore_errors=True)
    context["runner_cache"][cache_key] = result
    return result


def _visible_fact_status(fact: str, suite: dict) -> tuple[str, str]:
    if suite["status"] != "passed":
        return suite["status"], suite["detail"]
    facts = suite.get("facts") or {}
    if not facts:
        return "failed", "visible facts missing"
    def rows_for(language: str) -> dict:
        return (facts.get(language) or {}).get("task_rows") or {}
    if fact == "task_rows":
        missing = [language for language in facts
                   if not (rows_for(language).get("script", {}).get("row_visible")
                           and rows_for(language).get("environment", {}).get("row_visible"))]
        return ("passed", "script and environment rows visible") if not missing else ("failed", f"task rows missing for {missing}")
    if fact == "task_parameters":
        bad = []
        for language, payload in facts.items():
            script = (payload.get("task_rows") or {}).get("script") or {}
            for key in ("detail_contains_input", "detail_contains_output", "detail_contains_profile"):
                if not script.get(key):
                    bad.append(f"{language}:{key}")
        return ("passed", "detail projection contains input/output/profile parameters") if not bad else ("failed", "missing " + ", ".join(bad))
    if fact == "task_progress":
        bad = []
        for language, payload in facts.items():
            script = (payload.get("task_rows") or {}).get("script") or {}
            if script.get("progress_text") != "100%" or float(script.get("max_progress") or 0) < 0.99:
                bad.append(language)
        return ("passed", "terminal row progress is 100% after observed updates") if not bad else ("failed", f"bad progress for {bad}")
    if fact == "asset_notification":
        bad = []
        for language, payload in facts.items():
            notification = payload.get("asset_notification") or {}
            if not (notification.get("asset_added_seen") and notification.get("show_result_button_seen")
                    and notification.get("asset_id_matches")):
                bad.append(language)
        return ("passed", "assetAdded and result-card notification path observed") if not bad else ("failed", f"asset notification missing for {bad}")
    if fact == "process_tree":
        scan = suite.get("process_scan") or {}
        if not scan.get("supported"):
            return "not-executed", "process-tree oracle is implemented for Linux /proc only"
        if scan.get("main_mjs_seen") and scan.get("forbidden_mcp_count") == 0 and scan.get("orphan_count") == 0:
            return "passed", "owned main.mjs seen; no --mcp child and no post-exit orphan"
        return "failed", json.dumps(scan, ensure_ascii=False)
    if fact == "language_startup":
        missing = [language for language in ("en", "zh_CN") if language not in facts]
        invalid = [language for language, payload in facts.items()
                   if not ((payload.get("bilingual") or {}).get("task_titles_valid")
                           and (payload.get("bilingual") or {}).get("error_dialog_valid"))]
        if not missing and not invalid:
            return "passed", "English and Chinese task/error surfaces validated"
        return "failed", f"missing={missing} invalid={invalid}"
    return "failed", f"unknown visible fact {fact}"


def _execute_visible_fact(runner: dict, context: dict, check_id: str) -> dict:
    suite = _run_visible_suite(context)
    status, detail = _visible_fact_status(runner["fact"], suite)
    return {"status": status, "detail": detail, "duration_s": suite.get("duration_s"),
            "evidence_anchor": suite.get("evidence_anchor", "visible suite")}


def _execute_runner(runner: dict, context: dict, check_id: str) -> dict:
    if runner["kind"] == "compound":
        parts = [_execute_runner(part, context, f"{check_id}-{index}") for index, part in enumerate(runner["runners"], 1)]
        if any(part["status"] == "failed" for part in parts):
            status = "failed"
        elif all(part["status"] == "not-executed" for part in parts):
            status = "not-executed"
        elif all(part["status"] == "passed" for part in parts):
            status = "passed"
        else:
            status = "not-executed"
        return {"status": status,
                "detail": " | ".join(part.get("detail", "") for part in parts),
                "duration_s": round(sum(part.get("duration_s") or 0 for part in parts), 3),
                "evidence_anchor": "; ".join(part.get("evidence_anchor", "") for part in parts)}
    cache_key = json.dumps(runner, sort_keys=True, ensure_ascii=False)
    if runner["kind"] == "visible-fact":
        cache_key = "visible-fact:" + runner["fact"] + ":" + ",".join(context["visible_languages"])
    if cache_key in context["runner_cache"]:
        return context["runner_cache"][cache_key]
    if runner["kind"] == "node-test":
        result = _execute_node_test(runner, context, check_id)
    elif runner["kind"] == "cpp-test":
        result = _execute_cpp_test(runner, context, check_id)
    elif runner["kind"] == "visible-fact":
        result = _execute_visible_fact(runner, context, check_id)
    else:
        result = {"status": "not-executed", "detail": f"unknown runner kind {runner['kind']}",
                  "evidence_anchor": "row runner registry"}
    context["runner_cache"][cache_key] = result
    return result


def _runner_uses_binary(runner: dict, binary: str) -> bool:
    if runner.get("kind") == "cpp-test":
        return runner.get("binary") == binary
    if runner.get("kind") == "compound":
        return any(_runner_uses_binary(part, binary) for part in runner.get("runners", []))
    return False


def run_acceptance_row(row_id: str, args: argparse.Namespace, repo_root: Path) -> tuple[dict, int]:
    """Execute every defined subitem check for one partial matrix row."""
    _ensure_redactions()
    definitions = partial_row_check_definitions()
    if row_id not in definitions:
        raise ValueError(f"unknown acceptance row {row_id}")
    managed_root = args.managed_root or (repo_root / "build-managed")
    host = probe_host(repo_root, managed_root, args.build_dir)
    artifact_dir = repo_root / ROW_REPORT_DIR_REL
    artifact_dir.mkdir(parents=True, exist_ok=True)
    context = {"repo_root": repo_root, "managed_root": managed_root, "host": host,
               "artifact_dir": artifact_dir, "row": row_id, "runner_cache": {},
               "visible_languages": ["en", "zh_CN"] if row_id == "regression" else ["en"]}
    checks = []
    setup = []
    started = time.monotonic()
    if any(_runner_uses_binary(definition["runner"], "test_python_agent_mvp")
           for definition in definitions[row_id]):
        # The managed-Python cancel oracle intentionally requires an already
        # prepared environment ("Run the environment preparation E2E first").
        # Run that product arrange once per row instead of relying on another
        # row or a human having prepared build-managed/managed-env beforehand.
        setup.append(_execute_cpp_test(
            {"kind": "cpp-test", "binary": "test_python_agent_mvp",
             "test_spec": "Python agent prepares an environment and delivers a verified NDVI change mask",
             "needs_python_root": True, "timeout_s": 900},
            context, "managed-environment-arrange"))
    for definition in definitions[row_id]:
        result = _execute_runner(definition["runner"], context, definition["id"])
        check = {"id": definition["id"], "subitem": definition["subitem"], "title": definition["title"],
                 "status": result["status"], "evidence_level": definition["evidence_level"],
                 "evidence_anchor": result.get("evidence_anchor") or "row runner",
                 "detail": result.get("detail", ""), "negative": definition["negative"],
                 "input_fingerprint": _check_input_fingerprint(definition, host, managed_root)}
        if result.get("exit_code") is not None:
            check["exit_code"] = result["exit_code"]
        if result.get("duration_s") is not None:
            check["duration_s"] = result["duration_s"]
        checks.append(check)
    passed = sum(1 for check in checks if check["status"] == "passed")
    failed = sum(1 for check in checks if check["status"] == "failed")
    not_executed = sum(1 for check in checks if check["status"] == "not-executed")
    if failed:
        status = "failed"
    elif passed == len(checks):
        status = "passed"
    elif passed:
        status = "partial"
    else:
        status = "not-executed"
    report = {"schema": ROW_REPORT_SCHEMA, "row": row_id, "status": status,
              "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
              "duration_s": round(time.monotonic() - started, 3),
              "summary": {"total": len(checks), "passed": passed, "failed": failed,
                          "not_executed": not_executed},
              "setup": setup,
              "checks": checks}
    report_path = artifact_dir / f"{row_id}.json"
    report["report_anchor"] = _artifact_anchor(report_path, repo_root)
    _write_artifact(report_path, json.dumps(report, indent=2, ensure_ascii=False) + "\n", repo_root)

    results_path = repo_root / ROW_RESULTS_REL
    existing = {}
    if results_path.is_file():
        try:
            payload = json.loads(results_path.read_text(encoding="utf-8"))
            if payload.get("schema") == ROW_RESULTS_SCHEMA:
                existing = payload.get("rows") or {}
        except (json.JSONDecodeError, OSError):
            existing = {}
    existing[row_id] = {"status": status, "report_anchor": report["report_anchor"],
                        "generated_utc": report["generated_utc"], "checks": checks}
    merged = {"schema": ROW_RESULTS_SCHEMA,
              "generated_utc": report["generated_utc"], "rows": existing}
    _write_artifact(results_path, json.dumps(merged, indent=2, ensure_ascii=False) + "\n", repo_root)
    if failed:
        return report, EXIT_TEST_FAILED
    if not passed:
        return report, EXIT_NOT_EXECUTED
    return report, EXIT_OK



def _runner_node_files(runner: dict) -> list[str]:
    if runner["kind"] == "node-test":
        return list(runner["files"])
    if runner["kind"] == "compound":
        files: list[str] = []
        for part in runner["runners"]:
            files.extend(_runner_node_files(part))
        return files
    return []


def _replace_exact(path: Path, old: str, new: str, *, count: int = 1) -> None:
    text = path.read_text(encoding="utf-8")
    occurrences = text.count(old)
    if occurrences < count:
        raise RuntimeError(f"mutation anchor not found in {path.name}")
    path.write_text(text.replace(old, new, count), encoding="utf-8")


def _copy_negative_tree(files: list[str], repo_root: Path, destination: Path) -> Path:
    """Copy the minimum runnable negative-experiment tree; originals stay untouched."""
    root = destination / "tree"
    if any(file.startswith("pi/product-runtime/") for file in files):
        shutil.copytree(repo_root / "pi/product-runtime", root / "pi/product-runtime")
    if any(file.startswith("pi/test/") for file in files):
        (root / "pi").mkdir(parents=True, exist_ok=True)
        shutil.copytree(repo_root / "pi/test", root / "pi/test")
        for name in ("mcp_bridge.ts", "exp-rs-spatial.ts"):
            shutil.copy2(repo_root / "pi" / name, root / "pi" / name)
        snapshot = repo_root / "tests/surface_diff_snapshot.json"
        if snapshot.is_file():
            (root / "tests").mkdir(parents=True, exist_ok=True)
            shutil.copy2(snapshot, root / "tests/surface_diff_snapshot.json")
    return root


def _apply_copy_mutation(root: Path, mutation: str) -> str:
    """Apply one hostile production/test-harness mutation inside the copied tree."""
    if mutation == "auth-context-no-injected-resolvers":
        target = root / "pi/product-runtime/test/auth-context-fixture.mjs"
        _replace_exact(target,
                       "  authContext: {\n"
                       "    async env() { envQueries += 1; return undefined; },\n"
                       "    async fileExists() { fileQueries += 1; return false; },\n"
                       "  },\n", "")
        return "removed injected AuthContext resolvers from the copied auth fixture"
    if mutation == "controlled-default-resource-loader":
        target = root / "pi/product-runtime/controlled-session.mjs"
        _replace_exact(target,
                       "    resourceLoader: emptyResources(sdk.createExtensionRuntime, systemPrompt),\n", "")
        return "removed the empty product resource loader from the copied controlled session"
    if mutation == "controlled-endpoint-validation-removed":
        target = root / "pi/product-runtime/controlled-session.mjs"
        _replace_exact(target,
                       '  if (endpoint.protocol === "http:" && hostname !== "localhost"\n',
                       '  if (false && endpoint.protocol === "http:" && hostname !== "localhost"\n')
        return "disabled the plaintext non-loopback endpoint refusal in the copied controlled session"
    if mutation == "controlled-excluded-tools-removed":
        target = root / "pi/product-runtime/controlled-session.mjs"
        _replace_exact(target, '    noTools: "all",\n', "")
        _replace_exact(target, '    tools: customTools.map((tool) => tool.name),\n', "")
        _replace_exact(target, '    excludeTools: [...EXCLUDED_TOOLS],\n', "")
        return "removed the controlled built-in tool denylist/allowlist from the copied controlled session"
    if mutation == "bridge-wait-abort-check-removed":
        target = root / "pi/exp-rs-spatial.ts"
        _replace_exact(target,
                       'if (signal?.aborted) throw new Error("Aborted while waiting for execution");',
                       'if (false) throw new Error("Aborted while waiting for execution");')
        _replace_exact(target,
                       'if (signal?.aborted)\n                throw new Error("Aborted while waiting for execution");',
                       'if (false)\n                throw new Error("Aborted while waiting for execution");')
        return "disabled both wait-loop caller-abort checks in the copied extension shell"
    if mutation == "bridge-timeout-cancel-removed":
        target = root / "pi/mcp_bridge.ts"
        _replace_exact(target,
                       '        this.notify("notifications/cancelled", { requestId: id });\n        cleanup();\n        reject(\n          bridgeFailure(\n            `MCP request timed out: ${method}`,',
                       '        cleanup();\n        reject(\n          bridgeFailure(\n            `MCP request timed out: ${method}`,')
        return "removed the timeout-path server-side cancellation notification from the copied bridge"
    if mutation == "bridge-surface-or-drift-mutation":
        target = root / "tests/surface_diff_snapshot.json"
        payload = json.loads(target.read_text(encoding="utf-8"))
        if not payload.get("tools"):
            raise RuntimeError("surface snapshot mutation found no tools")
        original = payload["tools"][0].get("family")
        payload["tools"][0]["family"] = "negative-mutated-family"
        target.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
        return f"renamed the first copied surface family {original!r} so the bridged-family oracle must fail"
    raise RuntimeError(f"no copy-mutation recipe registered for {mutation}")



def run_visible_fact_negative_experiment(row_id: str, check_id: str, repo_root: Path) -> dict:
    """Mutate a copy of the stored visible-facts oracle and require failure."""
    definitions = partial_row_check_definitions()
    definition = next((item for item in definitions.get(row_id, []) if item["id"] == check_id), None)
    if definition is None or definition["negative"]["kind"] != "oracle-mutation":
        raise ValueError(f"unknown oracle-mutation check {row_id}/{check_id}")
    artifact_root = repo_root / ROW_REPORT_DIR_REL / f"visible-suite-{row_id}"
    facts = {}
    for path in sorted(artifact_root.glob("visible-facts-*.json")):
        language = path.stem.removeprefix("visible-facts-")
        facts[language] = json.loads(path.read_text(encoding="utf-8"))
    suite_path = artifact_root / "suite-result.json"
    scan = {}
    if suite_path.is_file():
        scan = (json.loads(suite_path.read_text(encoding="utf-8")).get("process_scan") or {}).copy()
    if not facts:
        raise RuntimeError("no visible-facts oracle is stored; run the row first")
    mutation = definition["negative"]["mutation"]
    note = ""
    if mutation == "visible-facts-drop-taskrow":
        first = next(iter(facts))
        facts[first]["task_rows"]["script"]["row_visible"] = False
        note = f"marked the {first} script row invisible in the copied facts"
    elif mutation == "visible-facts-blank-detail":
        first = next(iter(facts))
        facts[first]["task_rows"]["script"]["detail_contains_input"] = False
        note = f"blanked the {first} input-parameter detail fact"
    elif mutation == "visible-facts-zero-progress":
        first = next(iter(facts))
        facts[first]["task_rows"]["script"]["progress_text"] = "0%"
        facts[first]["task_rows"]["script"]["max_progress"] = 0.0
        note = f"rewrote the {first} terminal progress fact to zero"
    elif mutation == "visible-facts-clear-asset-added":
        first = next(iter(facts))
        facts[first]["asset_notification"]["asset_added_seen"] = False
        facts[first]["asset_notification"]["asset_id_matches"] = False
        note = f"cleared the {first} assetAdded fact"
    elif mutation == "visible-process-inject-mcp":
        scan["forbidden_mcp_count"] = 1
        scan["main_mjs_seen"] = True
        scan["orphan_count"] = 0
        note = "injected a forbidden --mcp process count into the copied process scan"
    elif mutation == "visible-facts-drop-language":
        facts.pop("zh_CN", None)
        note = "removed zh_CN from the copied bilingual facts"
    else:
        raise ValueError(f"no visible oracle mutation recipe for {mutation}")
    fact = definition["runner"]["fact"]
    status, detail = _visible_fact_status(fact, {"status": "passed", "facts": facts,
                                                  "process_scan": scan, "detail": "mutated copy"})
    sensitive = status == "failed"
    record = {"schema": "sicnu.pi-negative-experiment/1", "row": row_id, "check": check_id,
              "mutation": mutation, "mutation_note": note,
              "expected": "mutated facts copy fails the Python oracle",
              "observed_status": status, "observed_detail": detail, "sensitive": sensitive,
              "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}
    artifact_dir = repo_root / "build-logs/pi-acceptance/negative"
    record_path = artifact_dir / f"{row_id}-{check_id}-{mutation}.json"
    record["record_anchor"] = _artifact_anchor(record_path, repo_root)
    _write_artifact(record_path, json.dumps(record, indent=2, ensure_ascii=False) + "\n", repo_root)
    return record


def run_harness_negative_experiment(row_id: str, check_id: str, repo_root: Path,
                                    managed_root: Path | None = None, build_dir: Path | None = None) -> dict:
    """Prove a native row check cannot pass on empty evidence.

    The product negative inputs are embedded in the Catch2 harnesses themselves
    (stale approvals, hostile paths, cancellation races). Mutating production
    code merely to re-prove those historical oracles would be outside this
    track's write scope. The mutation here therefore attacks the evidence path:
    the same compiled binary is invoked with a non-matching filter. A vacuous
    runner that trusted the process exit code would pass it; the acceptance
    parser must reject the run because no executed-assertion evidence exists.
    """
    definitions = partial_row_check_definitions()
    definition = next((item for item in definitions.get(row_id, []) if item["id"] == check_id), None)
    if definition is None:
        raise ValueError(f"unknown negative-experiment check {row_id}/{check_id}")
    runner = definition["runner"]
    parts = runner["runners"] if runner["kind"] == "compound" else [runner]
    if any(part["kind"] not in ("cpp-test", "node-test") for part in parts):
        raise ValueError(f"check {check_id} does not use a cpp/node-test harness")
    managed_root = managed_root or (repo_root / "build-managed")
    build_dir = build_dir or (repo_root / ".build/linux-dev")
    host = probe_host(repo_root, managed_root, build_dir)
    for part in parts:
        if part["kind"] == "cpp-test" and host["binaries"].get(part["binary"]) is None:
            raise RuntimeError(f"negative harness requires built binary {part['binary']}")
    artifact_dir = repo_root / "build-logs/pi-acceptance/negative"
    artifact_dir.mkdir(parents=True, exist_ok=True)
    context = {"repo_root": repo_root, "managed_root": managed_root, "host": host,
               "artifact_dir": artifact_dir, "row": f"negative-{row_id}",
               "runner_cache": {}, "visible_languages": ["en"]}
    outcomes = []
    for index, part in enumerate(parts, 1):
        mutated_runner = dict(part)
        if part["kind"] == "cpp-test":
            mutated_runner["test_spec"] = f"zzz-no-such-pi-acceptance-test-{row_id}-{check_id}-{index}"
            outcomes.append(_execute_cpp_test(mutated_runner, context, f"{check_id}-empty-evidence-{index}"))
        else:
            mutated_runner["required_tests"] = [f"zzz no such pi acceptance node test {row_id}/{check_id}/{index}"]
            outcomes.append(_execute_node_test(mutated_runner, context, f"{check_id}-empty-evidence-{index}"))
    def rejected_empty(outcome: dict) -> bool:
        return outcome["status"] != "passed" and (
            "filter matched no tests" in outcome["detail"]
            or "no executed-assertion summary" in outcome["detail"]
            or "required test(s) not observed" in outcome["detail"]
            or outcome.get("exit_code") not in (None, 0))
    sensitive = all(rejected_empty(outcome) for outcome in outcomes)
    detail = " | ".join(outcome["detail"] for outcome in outcomes)
    anchor = "; ".join(outcome.get("evidence_anchor", "") for outcome in outcomes)
    record = {"schema": "sicnu.pi-negative-experiment/1", "row": row_id, "check": check_id,
              "mutation": f"{definition['negative']['mutation']}-empty-evidence-filter",
              "mutation_note": "invoked the same compiled harness with a non-matching test filter, producing no assertion evidence",
              "expected": "the evidence parser rejects the empty run instead of passing it",
              "observed_status": "failed" if sensitive else "passed",
              "observed_detail": detail, "sensitive": bool(sensitive),
              "evidence_anchor": anchor,
              "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}
    record_path = artifact_dir / f"{row_id}-{check_id}-{definition['negative']['mutation']}-empty-evidence.json"
    record["record_anchor"] = _artifact_anchor(record_path, repo_root)
    _write_artifact(record_path, json.dumps(record, indent=2, ensure_ascii=False) + "\n", repo_root)
    return record


def run_copy_negative_experiment(row_id: str, check_id: str, repo_root: Path,
                                 managed_root: Path | None = None, build_dir: Path | None = None) -> dict:
    """Run a copy-mutated Node check and require the copied check to fail.

    The mutation never touches repository sources. A green mutant means the
    acceptance check is insensitive and must not be trusted; a red mutant is
    the negative evidence required for the matrix row.
    """
    definitions = partial_row_check_definitions()
    definition = next((item for item in definitions.get(row_id, []) if item["id"] == check_id), None)
    if definition is None:
        raise ValueError(f"unknown check {row_id}/{check_id}")
    negative = definition["negative"]
    if negative["kind"] != "copy-mutate-node":
        raise ValueError(f"check {check_id} does not use copy-mutate-node")
    files = _runner_node_files(definition["runner"])
    if not files:
        raise ValueError(f"check {check_id} has no Node runner files")
    managed_root = managed_root or (repo_root / "build-managed")
    build_dir = build_dir or (repo_root / ".build/linux-dev")
    workspace = Path(tempfile.mkdtemp(prefix="pi-negative-copy-"))
    artifact_dir = repo_root / "build-logs/pi-acceptance/negative"
    artifact_dir.mkdir(parents=True, exist_ok=True)
    try:
        mutated_root = _copy_negative_tree(files, repo_root, workspace)
        mutation_note = _apply_copy_mutation(mutated_root, negative["mutation"])
        host = probe_host(repo_root, managed_root, build_dir)
        context = {"repo_root": repo_root, "managed_root": managed_root, "host": host,
                   "artifact_dir": artifact_dir, "row": f"negative-{row_id}", "runner_cache": {},
                   "visible_languages": ["en"]}
        def mutate_runner(runner: dict) -> dict:
            if runner["kind"] == "node-test":
                copy = dict(runner)
                copy["files"] = [str(mutated_root / file) for file in runner["files"]]
                return copy
            if runner["kind"] == "compound":
                copy = dict(runner)
                copy["runners"] = [mutate_runner(part) for part in runner["runners"]]
                return copy
            return runner
        result = _execute_runner(mutate_runner(definition["runner"]), context,
                                 f"{row_id}-{check_id}-{negative['mutation']}")
        sensitive = result["status"] == "failed"
        record = {"schema": "sicnu.pi-negative-experiment/1", "row": row_id, "check": check_id,
                  "mutation": negative["mutation"], "mutation_note": mutation_note,
                  "expected": "mutated copy fails the acceptance check",
                  "observed_status": result["status"], "observed_detail": result.get("detail", ""),
                  "sensitive": sensitive, "evidence_anchor": result.get("evidence_anchor"),
                  "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}
        record_path = artifact_dir / f"{row_id}-{check_id}-{negative['mutation']}.json"
        record["record_anchor"] = _artifact_anchor(record_path, repo_root)
        _write_artifact(record_path, json.dumps(record, indent=2, ensure_ascii=False) + "\n", repo_root)
        return record
    finally:
        shutil.rmtree(workspace, ignore_errors=True)


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _runner_binaries(runner: dict) -> list[str]:
    if runner.get("kind") == "cpp-test":
        return [runner["binary"]]
    if runner.get("kind") == "visible-fact":
        return ["visible_rows"]
    if runner.get("kind") == "compound":
        binaries: list[str] = []
        for part in runner.get("runners", []):
            binaries.extend(_runner_binaries(part))
        return binaries
    return []


def _stat_token(path: Path) -> dict:
    try:
        stat = path.stat()
    except OSError:
        return {"path": str(path), "missing": True}
    return {"path": str(path), "missing": False, "size": stat.st_size,
            "mtime_ns": stat.st_mtime_ns}


def _check_input_fingerprint(definition: dict, host: dict, managed_root: Path) -> str:
    """Fingerprint the inputs whose change invalidates a stored row result.

    This is not a security boundary against a hostile editor (someone who can
    edit evidence can edit the fingerprint too). It is the cheaper accidental-
    staleness oracle: driver/test/script edits, binary relinks and stage
    receipt changes all retire previously stored checks instead of letting
    them promote the current matrix by inheritance.
    """
    runner = definition["runner"]
    material = {"driver": _sha256_file(Path(__file__).resolve()),
                "node_files": {}, "bridge_sources": {}, "binaries": {}, "receipts": {}}
    node_files = sorted(set(_runner_node_files(runner)))
    for file_name in node_files:
        path = Path(file_name)
        if not path.is_absolute():
            path = Path(__file__).resolve().parents[1] / path
        try:
            material["node_files"][file_name] = _sha256_file(path)
        except OSError:
            material["node_files"][file_name] = "missing"
    if any(file_name.startswith("pi/test/") for file_name in node_files):
        for file_name in ("pi/mcp_bridge.ts", "pi/exp-rs-spatial.ts"):
            path = Path(__file__).resolve().parents[1] / file_name
            try:
                material["bridge_sources"][file_name] = _sha256_file(path)
            except OSError:
                material["bridge_sources"][file_name] = "missing"
    for binary in sorted(set(_runner_binaries(runner))):
        path = host.get("binaries", {}).get(binary)
        material["binaries"][binary] = _stat_token(Path(path)) if path else {"missing": True}
    stages = host.get("stages") or {}
    for key in ("sdk_receipt", "product_receipt"):
        path = stages.get(key)
        if path:
            try:
                material["receipts"][key] = _sha256_file(Path(path))
            except OSError:
                material["receipts"][key] = "missing"
    python_receipt = managed_root / "python-runtime/share/sicnu-geo-rs/python-runtime.json"
    if python_receipt.is_file():
        try:
            material["receipts"]["python_runtime"] = _sha256_file(python_receipt)
        except OSError:
            material["receipts"]["python_runtime"] = "missing"
    canonical = json.dumps(material, sort_keys=True, separators=(",", ":"))
    return hashlib.sha256(canonical.encode("utf-8")).hexdigest()


def _stored_row_results(repo_root: Path) -> dict:
    path = repo_root / ROW_RESULTS_REL
    try:
        payload = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}
    if payload.get("schema") != ROW_RESULTS_SCHEMA:
        return {}
    return payload.get("rows") or {}


def attach_check_results(rows: list, repo_root: Path, host: dict, managed_root: Path) -> None:
    """Merge fresh row-check outcomes into the additive checks[] matrix field."""
    definitions = partial_row_check_definitions()
    stored = _stored_row_results(repo_root)
    for row in rows:
        row_id = row["row"]
        if row_id not in definitions:
            continue
        stored_row = stored.get(row_id) or {}
        stored_checks = {check.get("id"): check for check in stored_row.get("checks", [])}
        checks = []
        for definition in definitions[row_id]:
            outcome = stored_checks.get(definition["id"])
            current_fingerprint = _check_input_fingerprint(definition, host, managed_root)
            if outcome and outcome.get("input_fingerprint") == current_fingerprint:
                check = {"id": definition["id"], "subitem": definition["subitem"],
                         "title": definition["title"], "status": outcome["status"],
                         "evidence_level": definition["evidence_level"],
                         "evidence_anchor": outcome.get("evidence_anchor") or stored_row.get("report_anchor"),
                         "detail": outcome.get("detail", ""),
                         "negative": definition["negative"]}
            elif outcome:
                check = {"id": definition["id"], "subitem": definition["subitem"],
                         "title": definition["title"], "status": "not-executed",
                         "evidence_level": definition["evidence_level"],
                         "evidence_anchor": outcome.get("evidence_anchor") or stored_row.get("report_anchor"),
                         "detail": "stored row evidence is stale because a driver/test/binary/stage input changed; rerun the row",
                         "negative": definition["negative"]}
            else:
                check = {"id": definition["id"], "subitem": definition["subitem"],
                         "title": definition["title"], "status": "not-executed",
                         "evidence_level": definition["evidence_level"],
                         "evidence_anchor": f"definition only; run `python scripts/pi_p4_acceptance.py --row {row_id}`",
                         "detail": "no fresh row-check result stored on this host",
                         "negative": definition["negative"]}
            checks.append(check)
        row["checks"] = checks
        summary = {"total": len(checks),
                   "passed": sum(1 for check in checks if check["status"] == "passed"),
                   "failed": sum(1 for check in checks if check["status"] == "failed"),
                   "not_executed": sum(1 for check in checks if check["status"] == "not-executed")}
        row["check_summary"] = summary
        if summary["total"] and summary["passed"] == summary["total"]:
            row["verdict"] = "passed"
            row["evidence_anchor"] = stored_row.get("report_anchor", row["evidence_anchor"])
        elif summary["passed"] or summary["failed"]:
            row["verdict"] = "partial"
            if stored_row.get("report_anchor"):
                row["evidence_anchor"] = stored_row["report_anchor"]

def preflight_rows(host: dict) -> list:
    """Row table: recorded verdict + live prerequisites for this host.

    The recorded verdict/evidence fields are maintained together with the
    evidence they cite (EVIDENCE.md matrix + the anchored artifacts); every
    runnability field is computed from the live probe above.
    """
    stages = host["stages"]
    tools = host["tools"]
    binaries = host["binaries"]
    stage_ready = bool(stages)
    missing_prefix = [] if host["pi_prefix_effective_valid"] else [
        {"kind": "env", "name": _TEST_ENV_NAMES["prefix"],
         "remedy": "export it at the merged PiRuntime+PiProduct install prefix "
                   "(assemble from stages like pi_p4_acceptance.py --local-service does, then verify with "
                   "prepare_pi_product.py --verify-install)"}]
    missing_python_root = [] if host["python_root_effective_valid"] else [
        {"kind": "env", "name": _TEST_ENV_NAMES["python_root"],
         "remedy": f"export it at the prepared managed-env root, or {_stage_remedy()}"}]

    def credential_missing() -> list:
        acquisition = {
            "key": "create/copy the API key in your model provider console",
            "endpoint": "copy that provider's OpenAI-compatible base URL",
            "model": "choose the provider model identifier approved for this acceptance",
        }
        items = []
        for role in _CREDENTIAL_ENV_ORDER:
            if not host["env"][role]:
                items.append({"kind": "env", "name": _CREDENTIAL_ROLE_LABELS[role],
                              "semantics": "presence-only; the value is read from the environment at run time and never recorded",
                              "remedy": f"{acquisition[role]}, then export the '{role}' acceptance variable "
                                        f"(exact name: {_ENV_NAME_REGISTRY}['{role}'])"})
        return items

    real_missing = credential_missing()
    if not host["prefix_env_valid"]:
        real_missing.append({"kind": "env", "name": _TEST_ENV_NAMES["prefix"],
                             "remedy": "export it at the merged install prefix (prepare_pi_product.py --verify-install passes)"})
    if not host["python_root_env_valid"]:
        real_missing.append({"kind": "env", "name": _TEST_ENV_NAMES["python_root"],
                             "remedy": f"export it at the prepared managed-env root, or {_stage_remedy()}"})

    def rows():
        yield {
            "row": "sdk_model_compatible", "title": "SDK 与模型兼容", "parent": None,
            "verdict": "passed", "evidence_level": "本机实跑（local-service 驱动级）",
            "evidence_anchor": "build-logs/pi-p4-real/report-local-service.json",
            "missing": ([] if stage_ready else [{"kind": "stage", "name": "pi-sdk + pi-product", "remedy": _stage_remedy()}]),
        }
        yield {
            "row": "p4_real_stepfun", "title": "P4 真实云端采样（StepFun，另列不混算）",
            "parent": "sdk_model_compatible",
            "verdict": "not-executed", "evidence_level": "not-executed（无云端凭据）",
            "evidence_anchor": "EVIDENCE.md §P4-REAL",
            "missing": real_missing,
        }
        yield {
            "row": "default_enforcement", "title": "默认行为收口", "parent": None,
            "verdict": "partial", "evidence_level": "Node 套件级（auth-context red/green + diagnostics 空集断言）",
            "evidence_anchor": "EVIDENCE.md Phase 1/5（auth-context 红绿两侧退出码）",
            "missing": [] if stages else [{"kind": "stage", "name": "pi-sdk（staged node + node_modules）", "remedy": _stage_remedy()}],
        }
        gui_missing = (
            ([] if binaries["gui_delivery"] is not None else
             [{"kind": "binary", "name": "test_python_agent_gui_delivery", "remedy": _build_remedy("test_python_agent_gui_delivery")}])
            + missing_python_root + missing_prefix)
        for row_id, title, level, anchor in (
            ("host_authority", "宿主权威", "本机实跑（dev 四组合级）", "build-logs/ctest-gui-fourway.log"),
            ("approval", "审批", "本机实跑（dev 四组合级，正向门 + visible-rows 审批门）", "build-logs/ctest-gui-fourway.log"),
        ):
            yield {"row": row_id, "title": title, "parent": None, "verdict": "partial",
                   "evidence_level": level, "evidence_anchor": anchor, "missing": list(gui_missing)}
        yield {"row": "ndvi", "title": "NDVI", "parent": None, "verdict": "passed",
               "evidence_level": "本机实跑（dev 四组合级 + Linux 发布探针 delivery 步：4x3 oracle 9 有效/4 变化/NoData 255）",
               "evidence_anchor": "build-logs/pi-p5-final-*/probe-report.json", "missing": list(gui_missing)}
        yield {
            "row": "cancel_fault", "title": "取消/故障", "parent": None,
            "verdict": "partial", "evidence_level": "本机实跑（C++ 回归级）",
            "evidence_anchor": "build-logs/ctest-gate4-cpp.log",
            "missing": [] if binaries["test_native_conversation_runtime"] is not None else
            [{"kind": "binary", "name": "test_native_conversation_runtime", "remedy": _build_remedy("test_native_conversation_runtime")}],
        }
        visible_missing = gui_missing + (
            [] if binaries["visible_rows"] is not None else
            [{"kind": "binary", "name": "test_pi_p5_visible_rows", "remedy": _build_remedy("test_pi_p5_visible_rows")}])
        for row_id, title, level in (
            ("result_ui", "结果界面",
             "本机实跑（Linux 发布探针级：结果卡点击上图 + 第二进程重开工程再上图，画布截图逐格对照掩膜）"),
            ("bilingual", "双语",
             "本机实跑（Linux 发布探针级：真实 Task Center 任务标题 + 错误弹窗，en/zh）"),
        ):
            yield {"row": row_id, "title": title, "parent": None, "verdict": "passed",
                   "evidence_level": level,
                   "evidence_anchor": "build-logs/pi-p5-final-*/probe-report.json",
                   "missing": list(visible_missing)}
        relocation_missing = []
        for tool_name in ("cmake", "ninja"):
            if not tools[tool_name]:
                relocation_missing.append({"kind": "tool", "name": tool_name, "remedy": f"install {tool_name} (release-package preset)"})
        if host["staged_python"] is None:
            relocation_missing.append({"kind": "stage", "name": "python-runtime", "remedy": _stage_remedy()})
        relocation_missing.append({
            "kind": "tool", "name": "pwsh",
            "semantics": "Windows 发布探针形态专用；本宿主缺失时该形态 not-executed-on-this-host，Linux 形态不受影响",
            "remedy": "run the Windows form on a Windows host with pwsh >= 7.4 (dispatch job platform-tests-optin/pi-p5-release-probe)"})
        yield {
            "row": "offline_relocation", "title": "离线/搬迁", "parent": None,
            "verdict": "partial",
            "evidence_level": "本机实跑（Linux 发布探针 relocation/isolation/cold_start 步 exit 0）；Windows 形态 not-executed",
            "evidence_anchor": "build-logs/pi-p5-final-*/probe-report.json",
            "missing": relocation_missing,
        }
        yield {
            "row": "deps_licenses", "title": "依赖/许可", "parent": None,
            "verdict": "passed", "evidence_level": "打包测试级（prepare/verify/install 三级 hash 链）",
            "evidence_anchor": "tests/test_pi_*packaging.py 全绿记录（EVIDENCE.md Phase 1/5）",
            "missing": [] if tools["python3"] else [{"kind": "tool", "name": "python3", "remedy": "install python >= 3.12"}],
        }
        yield {
            "row": "mcp_http_network_posture", "title": "MCP HTTP 网络形态", "parent": None,
            "verdict": "passed",
            "evidence_level": "本机实跑（真实 sicnu_geo_rs --mcp-http 进程的 r48 e2e：作用域/轮换/每客户端上限/Origin 拒绝；"
                              "wire 级 CORS 由 test_mcp_http_network_posture 钉住）",
            "evidence_anchor": "build-logs/pi-acceptance/rows/mcp_http_network_posture.json",
            "missing": ([] if binaries["sicnu_geo_rs"] is not None
                        else [{"kind": "binary", "name": "sicnu_geo_rs",
                               "remedy": _build_remedy("sicnu_geo_rs")}]),
        }
        yield {
            "row": "mcp_http_tls_push", "title": "MCP HTTP TLS 与通知推送", "parent": None,
            "verdict": "passed",
            "evidence_level": "本机实跑（真实 sicnu_geo_rs --mcp-http-tls-* 进程的 r49 e2e：TLS 握手/CA 固定/"
                              "SSE 推送/退避重连/会话隔离；降级路径由 test_mcp_http_tls 钉住）",
            "evidence_anchor": "build-logs/pi-acceptance/rows/mcp_http_tls_push.json",
            "missing": ([] if binaries["sicnu_geo_rs"] is not None
                        else [{"kind": "binary", "name": "sicnu_geo_rs",
                               "remedy": _build_remedy("sicnu_geo_rs")}]),
        }
        yield {
            "row": "mcp_http_headless_execution", "title": "MCP HTTP 无头执行端到端", "parent": None,
            "verdict": "passed",
            "evidence_level": "本机实跑（真实 sicnu_geo_rs --mcp-http 进程的 r50 e2e：无头会话内算法派发完成/"
                              "notifications 送达/resources/read 取回字节/run_workflow 文档化样例收敛/"
                              "非回环 https + 固定 CA 的远程形态；进程内桥接套件由 "
                              "test_mcp_http_headless_execution 钉住）",
            "evidence_anchor": "build-logs/pi-acceptance/rows/mcp_http_headless_execution.json",
            "missing": ([] if binaries["sicnu_geo_rs"] is not None
                        else [{"kind": "binary", "name": "sicnu_geo_rs",
                               "remedy": _build_remedy("sicnu_geo_rs")}]),
        }
        regression_missing = list(gui_missing)
        if not binaries["surface_mcp_host"]:
            regression_missing.append({"kind": "binary", "name": "surface_mcp_host",
                                       "remedy": _build_remedy("surface_mcp_host") + "（外部 Pi bridge 子项）"})
        yield {
            "row": "regression", "title": "回归", "parent": None,
            "verdict": "partial", "evidence_level": "本 track 车道级（backend/schema/四组合/Node/C++/打包）",
            "evidence_anchor": "EVIDENCE.md Phase 5",
            "missing": regression_missing,
        }

    return list(rows())


def run_preflight(args: argparse.Namespace, repo_root: Path) -> int:
    global REDACTIONS
    REDACTIONS = build_redactions()
    managed_root = args.managed_root or (repo_root / "build-managed")
    host = probe_host(repo_root, managed_root, args.build_dir)
    rows = preflight_rows(host)
    attach_check_results(rows, repo_root, host, managed_root)
    for row in rows:
        row["host_runnable"] = not row["missing"]
    for row in rows:
        # A row this host cannot run must say why. A row recorded as
        # not-executed on a host that DOES satisfy its prerequisites (all
        # credential roles present, stages valid) is a legitimate state —
        # runnable but not executed — and must not fail the preflight.
        if not row["host_runnable"] and not row["missing"]:
            raise RuntimeError(f"preflight row {row['row']} is not runnable without a listed prerequisite")
    if args.json:
        matrix_path = args.matrix_out or (repo_root / "build-logs" / "pi-acceptance" / "matrix.json")
        matrix_path.parent.mkdir(parents=True, exist_ok=True)
        report = {
            "schema": MATRIX_SCHEMA,
            "generated_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "host": {
                "platform": sys.platform,
                "managed_root": str(managed_root),
                "stages_ready": host["stages"] is not None,
                "staged_python": str(host["staged_python"]) if host["staged_python"] else None,
                "tools": host["tools"],
                "binaries": {name: str(path) if path else None for name, path in host["binaries"].items()},
                "env_presence_only": "credential variables report presence booleans; values are never read into this report",
            },
            "rows": rows,
        }
        payload = deidentify_paths(scrub(json.dumps(report, indent=2, ensure_ascii=False)), repo_root)
        matrix_path.write_text(payload + "\n", encoding="utf-8")
        print(f"P4 acceptance preflight: {len(rows)} rows -> {matrix_path}")
    else:
        print(f"P4 acceptance preflight: {len(rows)} rows")
    for row in rows:
        state = "runnable" if row["host_runnable"] else f"missing {len(row['missing'])}"
        print(f"  {row['row']:<22} {row['verdict']:<13} {state}")
        for missing in row["missing"]:
            print(f"    - [{missing['kind']}] {missing['name']}: {missing['remedy']}")
    return EXIT_OK  # preflight reports status; a missing prerequisite is not a driver failure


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
        }
    except subprocess.TimeoutExpired:
        return {
            "exit_code": None,
            "duration_s": round(time.monotonic() - started, 3),
            "timed_out": True,
            "console_summary": [],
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
    return main_with_argv(sys.argv[1:])


def main_with_argv(argv: list) -> int:
    parser = argparse.ArgumentParser(description="P4 acceptance driver (product Pi backend).")
    parser.add_argument("--language", default=None, choices=("en", "zh_CN"))
    parser.add_argument("--runs", type=int, default=1)
    parser.add_argument("--real", action="store_true", help="drive the real model endpoint")
    parser.add_argument("--local-service", action="store_true",
                        help="drive the real product runtime via the loopback acceptance service")
    parser.add_argument("--preflight", action="store_true",
                        help="list, per acceptance-matrix row, the missing prerequisites "
                             "(variable roles / tools / stages / binaries) with concrete remedies; "
                             "always exits 0 and never runs the acceptance itself")
    parser.add_argument("--row", choices=tuple(partial_row_check_definitions()), default=None,
                        help="execute the executable subitem checks for one partial matrix row "
                             "and merge the results into the row-check cache used by --preflight")
    parser.add_argument("--negative", metavar="ROW:CHECK", default=None,
                        help="run the registered negative experiment for one row check; "
                             "exit 0 only when the mutation is detected")
    parser.add_argument("--json", action="store_true",
                        help="with --preflight: also write the matrix JSON (sicnu.pi-acceptance/1) "
                             "to --matrix-out (default build-logs/pi-acceptance/matrix.json)")
    parser.add_argument("--matrix-out", type=Path, default=None,
                        help="matrix JSON path for --preflight --json "
                             "(default: build-logs/pi-acceptance/matrix.json under the repo root)")
    parser.add_argument("--managed-root", type=Path, default=None,
                        help="prepare_managed_env.sh stage root (default: <repo>/build-managed)")
    parser.add_argument("--samples", type=int, choices=(LOCAL_SAMPLE_COUNT,), default=LOCAL_SAMPLE_COUNT,
                        help="local-service suite size (fixed at three samples: tool loop, follow-up, provider error)")
    parser.add_argument("--build-dir", type=Path, default=Path(".build/linux-dev"))
    parser.add_argument("--bin", dest="binary", default=None, help="explicit test binary path")
    parser.add_argument(
        "--evidence-dir", type=Path, default=None,
        help="artifact directory (default: build-logs/pi-p4-real under --build-dir parent)")
    args = parser.parse_args(argv)

    if args.negative:
        if args.preflight or args.row or args.local_service or args.language is not None or args.real:
            parser.error("--negative does not combine with --preflight/--row/--local-service/--language/--real")
        repo_root = Path(__file__).resolve().parents[1]
        try:
            row_id, check_id = args.negative.split(":", 1)
        except ValueError:
            parser.error("--negative expects ROW:CHECK")
        definitions = partial_row_check_definitions()
        definition = next((item for item in definitions.get(row_id, []) if item["id"] == check_id), None)
        if definition is None:
            parser.error(f"unknown negative experiment {args.negative}")
        kind = definition["negative"]["kind"]
        if kind == "oracle-mutation":
            record = run_visible_fact_negative_experiment(row_id, check_id, repo_root)
        elif kind == "copy-mutate-node":
            record = run_copy_negative_experiment(row_id, check_id, repo_root,
                                                  args.managed_root, args.build_dir)
        else:
            record = run_harness_negative_experiment(row_id, check_id, repo_root,
                                                     args.managed_root, args.build_dir)
        print(f"negative experiment {args.negative}: "
              f"{'sensitive' if record['sensitive'] else 'INSENSITIVE'} "
              f"({record['observed_status']}; record: {record.get('record_anchor')})")
        return 0 if record["sensitive"] else 1

    if args.row:
        if args.preflight or args.local_service or args.language is not None or args.real:
            parser.error("--row does not combine with --preflight/--local-service/--language/--real")
        repo_root = Path(__file__).resolve().parents[1]
        report, code = run_acceptance_row(args.row, args, repo_root)
        summary = report.get("summary") or {"total": len(report.get("checks", [])), "passed": 0,
                                            "failed": 0, "not_executed": 0}
        print(f"P4 acceptance row {args.row}: {report['status']} "
              f"({summary['passed']}/{summary['total']} passed, {summary['failed']} failed, "
              f"{summary['not_executed']} not-executed; report: {report.get('report_anchor')})")
        if args.json:
            matrix_code = run_preflight(args, repo_root)
            if matrix_code != 0 and code == 0:
                code = matrix_code
        return code

    if args.preflight:
        if args.local_service or args.language is not None or args.real:
            parser.error("--preflight does not combine with --local-service/--language/--real")
        repo_root = Path(__file__).resolve().parents[1]
        return run_preflight(args, repo_root)

    if args.local_service:
        if args.language is not None:
            parser.error("--language does not apply to --local-service")
    else:
        if args.language not in ("en", "zh_CN"):
            parser.error("--language must be en or zh_CN (or pass --local-service)")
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

    if args.local_service:
        report, code = run_local_service(args, repo_root, pinned, evidence_dir)
        return code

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
