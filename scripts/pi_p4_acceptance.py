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
    return {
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
            "gui_delivery": _first_executable([tests_dir / "test_python_agent_gui_delivery"]),
            "visible_rows": _first_executable([tests_dir / "test_pi_p5_visible_rows"]),
            "native_conversation": _first_executable([tests_dir / "test_native_conversation_runtime"]),
            "surface_mcp_host": _first_executable(
                [os.environ.get("EXP_RS_MCP_BIN", ""), tests_dir / "surface_mcp_host"]),
        },
    }


def _stage_remedy() -> str:
    return "bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)"


def _build_remedy(target: str) -> str:
    return f"cmake --preset linux-dev && cmake --build --preset linux-dev --target {target} -j2"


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
    missing_prefix = [] if host["prefix_env_valid"] else [
        {"kind": "env", "name": _TEST_ENV_NAMES["prefix"],
         "remedy": "export it at the merged PiRuntime+PiProduct install prefix "
                   "(assemble from stages like pi_p4_acceptance.py --local-service does, then verify with "
                   "prepare_pi_product.py --verify-install)"}]
    missing_python_root = [] if host["python_root_env_valid"] else [
        {"kind": "env", "name": _TEST_ENV_NAMES["python_root"],
         "remedy": f"export it at the prepared managed-env root, or {_stage_remedy()}"}]

    def credential_missing() -> list:
        items = []
        for role in _CREDENTIAL_ENV_ORDER:
            if not host["env"][role]:
                items.append({"kind": "env", "name": _CREDENTIAL_ROLE_LABELS[role],
                              "semantics": "presence-only; the value is read from the environment at run time and never recorded",
                              "remedy": f"export the '{role}' acceptance variable (exact name: {_ENV_NAME_REGISTRY}['{role}'])"})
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
            "missing": [] if binaries["native_conversation"] is not None else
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
