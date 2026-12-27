#!/usr/bin/env python3
"""verification_ladder.py — layered local verification runner (task B,
Verification Platform 8.0).

One command that runs the repo's verification layers in resource-bounded,
resumable, machine-readable order — no online CI, no network:

    L0 compile-guards     header self-containment probes (sicnu_header_probes)
    L1 unit-core          observability/runtime unit suites
    L2 contract-known     contract fuzz + known-answer corpus + portability
    L3 integration-io     geospatial I/O contract suites (range cache, STAC,
                          atomic failures, raster contracts)
    L4 portability        platform/GDAL contracts (portable fault matrix,
                          external-process bridge)
    L5 stress-lifecycle   concurrency stress + POSIX fault injection +
                          worker host lifecycle
    L6 visual-optional    offscreen cartography/visual suites (skippable)
    L7 benchmarks         benchmark_quality7 + benchmark_scale8 (JSON out)
    L8 full-sweep         the whole ctest registration (bounded, long)

Design rules (mirrors TEST_INFRA.md + docs/verification/PLATFORM_EVIDENCE.md):
  * Test EXECUTABLES run directly (Catch2 exit code = lane verdict), never
    via the 3000-case ctest discovery, except L8 which uses ctest itself.
  * Environment governance from TEST_INFRA.md is applied here: offscreen
    Qt, compose IM, /usr/lib first on LD_LIBRARY_PATH, PYTHONHOME pinned to
    the configured interpreter's base prefix (CTestCustom.cmake policy).
  * Every lane item records one of: passed / failed / not-built / timeout /
    skipped. "not-built" and "skipped" are NEVER reported as pass.
  * Resumable: per-lane state persists in the state file; --resume skips
    lanes recorded passed in a previous invocation on the same build tree.
  * Bounded resources: tests run sequentially (one process at a time),
    builds use a bounded job count, every item has a hard timeout.

Usage:
    python3 scripts/verification_ladder.py --build-dir build \
        [--lanes L0,L1,L2] [--until L5] [--resume] [--json out.json] \
        [--build-jobs N] [--timeout-scale 1.0] [--list] [--strict]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

SCHEMA = "exp.verification.ladder.v1"

# ---------------------------------------------------------------------------
# Lane definitions. Each item: (label, executable-or-target, kind, timeout_s)
# kind: "target" (cmake --build target), "test" (run Catch2 executable),
#       "ctest" (ctest -U <regex>), "bench" (executable with --out JSON).
# Timeouts are generous upper bounds, not sleep-based waits: a healthy suite
# finishes far below them; the bound exists so a hang cannot eat the host.
# ---------------------------------------------------------------------------

LANES: dict[str, dict] = {
    "L0": {
        "title": "compile-guards",
        "description": "header self-containment probes (failure class F1)",
        "items": [("header_probes", "sicnu_header_probes", "target", 600)],
    },
    "L1": {
        "title": "unit-core",
        "description": "observability/runtime unit suites",
        "items": [
            ("trace_contract", "test_trace_contract", "test", 120),
            ("fault_registry", "test_fault_registry", "test", 120),
            ("diagnostic_report", "test_diagnostic_report", "test", 60),
            ("trace_chain_8", "test_trace_chain_8", "test", 300),
        ],
    },
    "L2": {
        "title": "contract-known",
        "description": "bounded contract fuzz + known-answer corpus + portability",
        "items": [
            ("fuzz_io", "test_contract_fuzz_io", "test", 180),
            ("fuzz_lang", "test_contract_fuzz_lang", "test", 180),
            ("fuzz_data", "test_contract_fuzz_data", "test", 180),
            ("known_answer_corpus", "test_known_answer_corpus", "test", 180),
            ("portability_contract", "test_portability_contract", "test", 180),
            # Worker-IPC splitting fuzz: pathologically slow on Windows
            # named-pipe emulation; 900s is the honest upper bound before the
            # host-limitation classification kicks in.
            ("fuzz_ipc", "test_contract_fuzz_ipc", "test", 900),
            ("known_answer_corpus_8", "test_known_answer_corpus_8", "test", 180),
            # Contract Platform 9.0 (unified contract projection guards):
            # implementation↔schema equality, command/help/action reference
            # graph, diagnostics census, capability floors, and the
            # mutation-proven scanners + snapshot freshness.
            # Platform-11 host note: the projection/census suites walk the
            # whole src/ tree (minutes on Windows NTFS); these bounds stay
            # generous-upper-bounds, sized from measured wall time.
            ("contract_platform_9", "test_contract_platform_9", "test", 900),
            ("contract_projection_9", "test_contract_projection_9", "test", 900),
            ("command_contract_9", "test_command_contract_9", "test", 180),
            ("diagnostics_contract_9", "test_diagnostics_contract_9", "test", 180),
            ("capability_contract_9", "test_capability_contract_9", "test", 180),
            # Verification Platform 10.0 (scientific contracts + drift
            # gates + metamorphic/replay/seed/fuzz lanes):
            ("scientific_contract_10", "test_scientific_contract_10", "test", 300),
            ("drift_projection_10", "test_drift_projection_10", "test", 300),
            ("science_verification_10", "test_science_verification_10", "test", 300),
            # Verification Platform 11.0 (F09 census 2.0 + determinism
            # truth + metamorphic/reference/failure lanes):
            ("contract_census_11", "test_contract_census_11", "test", 1200),
            ("contract_determinism_11", "test_contract_determinism_11", "test", 600),
            ("metamorphic_11", "test_verification_metamorphic_11", "test", 300),
            ("numeric_reference_11", "test_verification_numeric_reference_11",
             "test", 300),
            ("mutation_kill_11", "test_mutation_kill_11", "test", 300),
            ("failure_11", "test_verification_failure_11", "test", 300),
            ("cross_surface_11", "test_contract_cross_surface_11", "test", 300),
        ],
    },
    "L3": {
        "title": "integration-io",
        "description": "geospatial I/O contract suites",
        "items": [
            ("io_uri", "test_io_uri", "test", 180),
            ("io_paths", "test_io_paths", "test", 180),
            ("io_range_cache", "test_io_range_cache", "test", 300),
            ("io_remote_range", "test_io_remote_range", "test", 300),
            ("io_remote_validator", "test_io_remote_validator", "test", 180),
            ("io_atomic_failures", "test_io_atomic_failures", "test", 300),
            ("io_raster_contract", "test_io_raster_contract", "test", 300),
            ("io_grid_descriptor", "test_io_grid_descriptor", "test", 180),
            ("io_stac", "test_io_stac", "test", 180),
        ],
    },
    "L4": {
        "title": "portability",
        "description": "portable fault matrix + platform bridges",
        "items": [
            ("fault_matrix", "test_fault_matrix", "test", 300),
            ("exprs_ipc", "test_exprs_ipc", "test", 300),
            ("fuzz_ops", "test_contract_fuzz_ops", "test", 300),
        ],
    },
    "L5": {
        "title": "stress-lifecycle",
        "description": "concurrency stress, POSIX fault injection, worker host",
        "items": [
            ("concurrency_stress", "test_concurrency_stress", "test", 600),
            # Capability-aware (Platform 11.0): POSIX-only fault injection is
            # skipped with an explicit host reason on non-POSIX hosts instead
            # of a misleading not-built/failed verdict.
            ("fault_injection_posix", "test_fault_injection", "test", 300,
             {"posix": True}),
            ("worker_host", "test_worker_host", "test", 600),
        ],
    },
    "LS": {
        "title": "sanitizer",
        "description": "ASan-instrumented core suites in a separate sanitizer "
                       "build tree (pass --asan-build-dir; without one the "
                       "lane reports not-built — it is never silently green)",
        "optional": True,
        "items": [
            ("asan_trace_contract", "test_trace_contract", "asan-test", 300),
            ("asan_contract_projection_9", "test_contract_projection_9",
             "asan-test", 600),
            ("asan_fault_registry", "test_fault_registry", "asan-test", 300),
        ],
    },
    "L6": {
        "title": "visual-optional",
        "description": "offscreen visual suites (skippable without loss of honor)",
        "optional": True,
        "items": [
            ("mapspec_visual", "test_mapspec", "test", 600),
        ],
    },
    "L7": {
        "title": "benchmarks",
        "description": "micro + scale baselines (evidence, never a gate)",
        "items": [
            ("quality7", "benchmark_quality7", "bench", 600),
            ("scale8", "benchmark_scale8", "bench", 1800),
            ("contract9", "benchmark_contract9", "bench", 300),
        ],
    },
    "L8": {
        "title": "full-sweep",
        "description": "entire ctest registration (long; the ladder's backstop)",
        "optional": True,
        "items": [("ctest_all", ".*", "ctest", 14400)],
    },
}

LANE_ORDER = ["L0", "L1", "L2", "L3", "L4", "L5", "LS", "L6", "L7", "L8"]


def find_binary(build_dir: Path, name: str) -> Path | None:
    """Locate a test/bench executable in the build tree (tests/ first, then
    the build root and per-module dirs — matches the tree's output layouts).
    Capability-aware (Platform 11.0): on Windows executables carry .exe, so
    both spellings are probed; a bare name that exists only as a directory
    entry never counts."""
    stems = [name]
    exe_suffix = ".exe" if os.name == "nt" else ""
    if exe_suffix and not name.endswith(exe_suffix):
        stems.append(name + exe_suffix)
    candidates = []
    for stem in stems:
        candidates += [
            build_dir / "tests" / stem,
            build_dir / stem,
            build_dir / "tests" / "support" / stem,
            # multi-config generators (Visual Studio / Xcode) nest per-config dirs
            build_dir / "tests" / "Release" / stem,
            build_dir / "tests" / "Debug" / stem,
            build_dir / "Release" / stem,
            build_dir / "Debug" / stem,
        ]
    for cand in candidates:
        if cand.is_file() and os.access(cand, os.X_OK):
            return cand
    return None


def _add_file_stat(digest: "hashlib._Hash", path: Path,
                   root: Path | None = None) -> bool:
    """Add a deterministic file identity fragment (path, size, mtime)."""
    try:
        stat = path.lstat()
    except OSError:
        return False
    rel = path.relative_to(root).as_posix() if root else path.as_posix()
    digest.update(rel.encode("utf-8", "surrogateescape") + b"\0")
    digest.update(f"{stat.st_size}:{stat.st_mtime_ns}\0".encode("ascii"))
    return True


def _add_tree_stats(digest: "hashlib._Hash", root: Path) -> int:
    """Fingerprint a build-artifact directory in deterministic order."""
    count = 0
    if not root.is_dir():
        return count
    for base, dirnames, filenames in os.walk(root):
        dirnames.sort()
        filenames.sort()
        for filename in filenames:
            if _add_file_stat(digest, Path(base) / filename, root):
                count += 1
    return count


def binary_identity(binary: Path, current_sha: str) -> str:
    digest = hashlib.sha256()
    digest.update(f"binary\0{current_sha}\0".encode("ascii", "replace"))
    _add_file_stat(digest, binary)
    return digest.hexdigest()


def target_identity(build_dir: Path, target: str, current_sha: str) -> str:
    """Identity for a CMake target pass: source revision plus the target's
    artifact/deps mtime set. This is intentionally not just the git SHA — a
    rebuild at the same revision must invalidate the recorded compile pass."""
    digest = hashlib.sha256()
    digest.update(f"target\0{target}\0{current_sha}\0".encode("utf-8", "replace"))
    _add_file_stat(digest, build_dir / "CMakeCache.txt")
    artifact_count = 0
    for root in (build_dir / "CMakeFiles" / f"{target}.dir",
                 build_dir / "tests" / "CMakeFiles" / f"{target}.dir"):
        artifact_count += _add_tree_stats(digest, root)
    digest.update(f"artifacts:{artifact_count}\0".encode("ascii"))
    return digest.hexdigest()


def _repo_root_from_build_dir(build_dir: Path) -> Path | None:
    """The configured source tree, parsed from the generated top-level
    CTestTestfile.cmake header ("# Source directory: <path>")."""
    header = build_dir / "CTestTestfile.cmake"
    try:
        for line in header.read_text(errors="replace").splitlines():
            if line.startswith("# Source directory:"):
                candidate = Path(line.split(":", 1)[1].strip())
                return candidate if candidate.is_dir() else None
    except OSError:
        return None
    return None


def _strip_cmake_comments(text: str) -> str:
    """Blank `#` comments to spaces, preserving length and newlines.

    Generated CTestTestfile.cmake headers carry `#` comment lines with the
    source/build paths; a `#` outside quoted or [=[bracketed]=] arguments is
    a CMake comment, not command text. Without stripping, a comment holding
    an unmatched `add_test(` (e.g. inside a path) is read as an invocation
    whose open paren swallows the real registrations that follow it."""
    out = list(text)
    i = 0
    while i < len(text):
        char = text[i]
        if char == '"':
            i += 1
            while i < len(text) and text[i] != '"':
                i += 2 if text[i] == "\\" else 1
            i += 1
            continue
        if char == "[":
            bracket = re.match(r"\[=*\[", text[i:])
            if bracket:
                close = "]" + "=" * (bracket.end() - 2) + "]"
                end = text.find(close, i + bracket.end())
                i = len(text) if end < 0 else end + len(close)
                continue
        if char == "#":
            end = text.find("\n", i)
            end = len(text) if end < 0 else end
            for j in range(i, end):
                out[j] = " "
            i = end
            continue
        i += 1
    return "".join(out)


def _iter_add_test_invocations(text: str):
    """Yield the raw argument text of every add_test(...) invocation.

    A plain regex like `add_test\\s*\\((.*?)\\)` truncates at the first `)`
    even when that paren sits inside a quoted or [=[bracketed]=] argument —
    e.g. a build path containing `)` — silently dropping the executable
    entries after it and letting a rebuild stale-resume. Scan with a small
    quote/bracket-aware lexer instead."""
    text = _strip_cmake_comments(text)
    pos = 0
    while True:
        match = re.search(r"add_test\s*\(", text[pos:])
        if not match:
            return
        i = pos + match.end()
        start = i
        depth = 1
        while i < len(text) and depth:
            char = text[i]
            if char == '"':
                i += 1
                while i < len(text) and text[i] != '"':
                    i += 2 if text[i] == "\\" else 1
                i += 1
                continue
            if char == "[":
                bracket = re.match(r"\[=*\[", text[i:])
                if bracket:
                    close = "]" + "=" * (bracket.end() - 2) + "]"
                    end = text.find(close, i + bracket.end())
                    i = len(text) if end < 0 else end + len(close)
                    continue
            if char == "(":
                depth += 1
            elif char == ")":
                depth -= 1
                if depth == 0:
                    yield text[start:i]
            i += 1
        pos = i


def _registered_test_binaries(build_dir: Path) -> list[Path]:
    """Executables the ctest registration actually runs.

    This covers both the TEST_EXECUTABLE entries of generated Catch2
    discovery include files (#2795) and executable build-tree argv entries of
    bare `add_test(...)` registrations (#2957). The latter is where generated
    `$<TARGET_FILE:...>` CLI/fixture dependencies land; without them a rebuild
    at unchanged registration text could stale-resume."""
    executables: set[Path] = set()
    include_pattern = re.compile(r"TEST_EXECUTABLE\s+\[==\[(.*?)\]==\]")
    quoted_arg_pattern = re.compile(r'"((?:\\.|[^"\\])*)"')
    for base, _dirnames, filenames in os.walk(build_dir):
        for filename in filenames:
            if not filename.endswith("_include.cmake") and filename != "CTestTestfile.cmake":
                continue
            path = Path(base) / filename
            try:
                text = path.read_text(errors="replace")
            except OSError:
                continue
            if filename.endswith("_include.cmake"):
                for match in include_pattern.finditer(text):
                    candidate = Path(match.group(1).strip())
                    if candidate.is_file():
                        executables.add(candidate.resolve())
                continue
            for invocation in _iter_add_test_invocations(text):
                for argument in quoted_arg_pattern.finditer(invocation):
                    candidate = Path(argument.group(1).replace('\\"', '"'))
                    if not candidate.is_absolute():
                        continue
                    try:
                        candidate.relative_to(build_dir)
                    except ValueError:
                        continue
                    if candidate.is_file() and (
                            os.access(candidate, os.X_OK)
                            or candidate.suffix.lower() == ".exe"):
                        executables.add(candidate.resolve())
    return sorted(executables)


def _tests_source_identity(digest: "hashlib._Hash", repo_root: Path) -> int:
    """Content hash of the test sources (tests/** .cpp/.cc/.h/.hpp/.py).
    An edited-but-not-yet-rebuilt test must also invalidate the recorded
    pass — the safe direction is a redundant re-run, never a reused pass."""
    source_root = repo_root / "tests"
    if not source_root.is_dir():
        return 0
    count = 0
    for path in sorted(p for p in source_root.rglob("*")
                       if p.suffix in (".cpp", ".cc", ".h", ".hpp", ".py")):
        try:
            data = path.read_bytes()
        except OSError:
            continue
        digest.update(path.relative_to(repo_root).as_posix()
                      .encode("utf-8", "surrogateescape") + b"\0")
        digest.update(str(len(data)).encode("ascii") + b"\0")
        digest.update(hashlib.sha256(data).digest())
        count += 1
    return count


def ctest_registration_identity(build_dir: Path, current_sha: str) -> str:
    """Identity for a ctest pass (#2795): source revision, the generated
    ctest registration content (including Catch2 discovery include files),
    the REGISTERED test executables (path/size/mtime — a rebuild invalidates
    the recorded pass even when the registration text is unchanged), and the
    test source tree content (an edited-but-not-rebuilt test invalidates
    too). Resuming over any of these changes is refused: the lane re-runs."""
    digest = hashlib.sha256()
    digest.update(f"ctest\0{current_sha}\0".encode("ascii", "replace"))
    count = 0
    referenced: set[Path] = set()
    for base, dirnames, filenames in os.walk(build_dir):
        dirnames.sort()
        filenames.sort()
        for filename in filenames:
            if filename != "CTestTestfile.cmake" and not filename.endswith("_include.cmake"):
                continue
            path = Path(base) / filename
            try:
                data = path.read_bytes()
            except OSError:
                continue
            rel = path.relative_to(build_dir).as_posix()
            digest.update(rel.encode("utf-8", "surrogateescape") + b"\0")
            digest.update(str(len(data)).encode("ascii") + b"\0")
            digest.update(data)
            count += 1
    digest.update(f"registrations:{count}\0".encode("ascii"))
    binaries = _registered_test_binaries(build_dir)
    for binary in binaries:
        try:
            _add_file_stat(digest, binary, build_dir)
        except ValueError:
            # A TEST_EXECUTABLE outside the build tree has no build-dir-
            # relative form; hash it whole-path instead of crashing the
            # identity computation (review #2 P3).
            digest.update(binary.as_posix().encode("utf-8", "surrogateescape") + b"\0")
            try:
                stat = binary.lstat()
                digest.update(f"{stat.st_size}:{stat.st_mtime_ns}\0".encode("ascii"))
            except OSError:
                pass
    digest.update(f"binaries:{len(binaries)}\0".encode("ascii"))
    repo_root = _repo_root_from_build_dir(build_dir)
    sources = _tests_source_identity(digest, repo_root) if repo_root else 0
    digest.update(f"sources:{sources}\0".encode("ascii"))
    return digest.hexdigest()


def item_identity(kind: str, build_dir: Path, name: str, current_sha: str,
                  asan_dir: Path | None = None) -> str | None:
    """Identity a resumed pass must match, for every executable item kind."""
    if kind in ("test", "bench"):
        binary = find_binary(build_dir, name)
        return binary_identity(binary, current_sha) if binary else None
    if kind == "asan-test":
        binary = find_binary(asan_dir, name) if asan_dir else None
        return binary_identity(binary, current_sha) if binary else None
    if kind == "target":
        return target_identity(build_dir, name, current_sha)
    if kind == "ctest":
        return ctest_registration_identity(build_dir, current_sha)
    return None


def host_capabilities() -> dict:
    """Capability declarations for the executing host (Platform 11.0):
    reported verbatim in the results JSON and consulted by per-item
    `requires` clauses so an unsupported item is skipped with an explicit
    host reason, never mis-reported as failed."""
    is_posix = os.name == "posix"
    return {
        "platform": sys.platform,
        "os_name": os.name,
        "cpus": os.cpu_count(),
        "posix": is_posix,
        "exe_suffix": ".exe" if os.name == "nt" else "",
    }


def item_requirements_met(requires: dict | None, host: dict) -> tuple[bool, str]:
    if not requires:
        return True, ""
    for key, wanted in requires.items():
        if key not in host:
            return False, f"unknown capability '{key}'"
        if bool(host[key]) != bool(wanted):
            return False, f"host {key}={host[key]} but item requires {wanted}"
    return True, ""


def build_target(build_dir: Path, target: str, jobs: int,
                 timeout: float) -> tuple[str, str]:
    cmd = ["cmake", "--build", str(build_dir), "--target", target, "--parallel", str(jobs)]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              timeout=timeout)
    except subprocess.TimeoutExpired:
        return "timeout", f"exceeded {timeout:.0f}s build budget"
    if proc.returncode != 0:
        return "failed", (proc.stdout + proc.stderr)[-4000:]
    return "passed", ""


def governed_env(build_dir: Path) -> dict[str, str]:
    """TEST_INFRA.md environment policy, applied for direct binary runs."""
    env = dict(os.environ)
    env["QT_QPA_PLATFORM"] = "offscreen"
    env["QT_IM_MODULE"] = "compose"
    env["XMODIFIERS"] = "@im=none"
    # /usr/lib first (conda libxml2 shadowing policy, #730).
    ld = env.get("LD_LIBRARY_PATH", "")
    parts = [p for p in ld.split(os.pathsep) if p]
    if "/usr/lib" not in parts:
        parts.insert(0, "/usr/lib")
    env["LD_LIBRARY_PATH"] = os.pathsep.join(parts)
    # PYTHONHOME = base prefix of the CMake-configured interpreter; stdlib +
    # site-packages prepended (embedded Python init contract, #730).
    cache = build_dir / "CMakeCache.txt"
    if cache.is_file():
        match = re.search(r"^Python_EXECUTABLE:FILEPATH=(.+)$", cache.read_text(), re.M)
        if match:
            py = Path(match.group(1).strip())
            if py.is_file():
                try:
                    probe = subprocess.run(
                        [str(py), "-c",
                         "import json,sys,sysconfig;print(json.dumps("
                         "{"
                         "'base': sys.base_prefix,"
                         "'stdlib': sysconfig.get_paths()['stdlib'],"
                         "'platstdlib': sysconfig.get_paths()['platstdlib'],"
                         "'purelib': sysconfig.get_paths()['purelib'],"
                         "'platlib': sysconfig.get_paths()['platlib']"
                         "}))"],
                        capture_output=True, text=True, timeout=30,
                    )
                    if probe.returncode == 0:
                        p = json.loads(probe.stdout)
                        env["PYTHONHOME"] = p["base"]
                        pythonpath = [p["stdlib"], p["platstdlib"], p["purelib"],
                                      p["platlib"]]
                        if env.get("PYTHONPATH"):
                            pythonpath.append(env["PYTHONPATH"])
                        env["PYTHONPATH"] = os.pathsep.join(
                            [x for x in pythonpath if x])
                        env["SICNU_PYTHON_EXECUTABLE"] = str(py)
                        env["PYTHONEXECUTABLE"] = str(py)
                except (subprocess.TimeoutExpired, ValueError, KeyError, OSError):
                    pass
    env.setdefault("LSAN_OPTIONS", "detect_leaks=0")
    return env


# ADR 0146 offline-degradation contract: a transport-dependent test binary
# that finds its prerequisites unavailable prints `sicnu-skip: <reason-code>`
# on stdout and exits 77 (GNU "skipped test" convention). The ladder maps
# that to the distinct `skipped` verdict — never `passed`, never `timeout`.
SKIP_EXIT_CODE = 77
SKIP_SENTINEL = "sicnu-skip:"


def run_executable(binary: Path, env: dict, timeout: float,
                   extra_args: list[str] | None = None) -> tuple[str, str, float]:
    started = time.monotonic()
    try:
        proc = subprocess.run(
            [str(binary)] + (extra_args or []),
            capture_output=True, text=True, timeout=timeout, env=env,
            cwd=str(binary.parent),
        )
    except subprocess.TimeoutExpired:
        return "timeout", f"exceeded {timeout:.0f}s budget", time.monotonic() - started
    except OSError as exc:
        return "failed", f"spawn error: {exc}", time.monotonic() - started
    elapsed = time.monotonic() - started
    if proc.returncode == 0:
        return "passed", "", elapsed
    reason = next(
        (line.strip() for line in proc.stdout.splitlines()
         if line.strip().startswith(SKIP_SENTINEL)),
        None,
    )
    if proc.returncode == SKIP_EXIT_CODE:
        # ADR 0153 deliberately permits exit 77 without a sentinel, but the
        # detail still says so explicitly instead of inventing a reason.
        return "skipped", reason or "exit-77 without a reason code", elapsed
    if SKIP_SENTINEL in proc.stdout:
        return ("failed",
                f"broken skip contract: stdout carries {SKIP_SENTINEL!r} "
                f"but exit code is {proc.returncode}, not {SKIP_EXIT_CODE}",
                elapsed)
    tail = (proc.stdout + "\n" + proc.stderr)[-4000:]
    return "failed", tail, elapsed


_CTEST_NO_TESTS_SUPPORTED: bool | None = None


def _ctest_supports_no_tests() -> bool:
    """Whether this ctest accepts --no-tests=error (CMake >= 3.18).

    An unsupported flag would turn every ctest lane into a usage error, so the
    capability is probed once instead of assumed.
    """
    global _CTEST_NO_TESTS_SUPPORTED
    if _CTEST_NO_TESTS_SUPPORTED is None:
        try:
            probe = subprocess.run(["ctest", "--help"], capture_output=True,
                                   text=True, timeout=60)
            _CTEST_NO_TESTS_SUPPORTED = "--no-tests" in (probe.stdout or "")
        except (OSError, subprocess.SubprocessError):
            _CTEST_NO_TESTS_SUPPORTED = False
    return _CTEST_NO_TESTS_SUPPORTED


def run_ctest(build_dir: Path, pattern: str, jobs: int, timeout: float,
              env: dict) -> tuple[str, str, float]:
    started = time.monotonic()
    cmd = ["ctest", "--test-dir", str(build_dir), "-R", pattern,
           "--output-on-failure", "-j", str(max(1, jobs)),
           "--timeout", str(int(timeout))]
    # "-R" that selects nothing exits 0 by default, so an empty registration
    # (a whole conditional gate in tests/CMakeLists.txt evaluating false, or a
    # CTest discovery drift) would be reported as "passed" on a lane that ran
    # no test at all. Refuse to call that success.
    if _ctest_supports_no_tests():
        cmd.append("--no-tests=error")
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              timeout=timeout * 4, env=env)
    except subprocess.TimeoutExpired:
        return "timeout", f"exceeded {timeout * 4:.0f}s wall budget", time.monotonic() - started
    elapsed = time.monotonic() - started
    if proc.returncode == 0:
        return "passed", "", elapsed
    combined = (proc.stdout + "\n" + proc.stderr)
    if "No tests were found" in combined:
        return ("failed",
                f"ctest matched no test for pattern {pattern!r}: the lane ran "
                "nothing, so it proves nothing (registration drift?)",
                elapsed)
    return "failed", combined[-4000:], elapsed


def load_state(path: Path) -> dict:
    if path.is_file():
        try:
            return json.loads(path.read_text())
        except json.JSONDecodeError:
            pass
    return {}


def _default_build_jobs() -> int:
    """Shared-host memory governance (R13-I): an externally pinned
    CMAKE_BUILD_PARALLEL_LEVEL always wins over the default, so a caller's
    -j2 can never be silently amplified by this script."""
    env = os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL")
    if env:
        try:
            value = int(env)
        except ValueError:
            raise SystemExit(
                f"CMAKE_BUILD_PARALLEL_LEVEL must be an integer, got {env!r}")
        if value < 1:
            raise SystemExit(
                f"CMAKE_BUILD_PARALLEL_LEVEL must be >= 1, got {env!r}")
        return value
    return min(2, os.cpu_count() or 1)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", default="build", help="CMake build tree")
    parser.add_argument("--lanes", default="L0,L1,L2,L3,L4,L5,L7",
                        help="comma list of lanes (default: everything except optional L6/L8)")
    parser.add_argument("--until", default=None, help="run lanes up to and including this one")
    parser.add_argument("--resume", action="store_true",
                        help="skip lane items recorded passed in the state file")
    parser.add_argument("--list", action="store_true", help="list lanes and exit")
    parser.add_argument("--json", default=None, help="write machine-readable results here")
    parser.add_argument("--build-jobs", type=int, default=None,
                        help="parallel jobs for build targets (bounded; env "
                             "CMAKE_BUILD_PARALLEL_LEVEL sets the default; "
                             "default without a pin: min(2, cpus); larger "
                             "values are an explicit opt-in for larger hosts)")
    parser.add_argument("--ctest-jobs", type=int, default=1,
                        help="parallel jobs for the L8 ctest lane (default 1)")
    parser.add_argument("--timeout-scale", type=float, default=1.0,
                        help="multiply every item timeout (slow hosts)")
    parser.add_argument("--bench-out-dir", default=None,
                        help="where benchmark JSON lands (default <build-dir>/benchmarks)")
    parser.add_argument("--bench-tier", choices=("quick", "full"), default="quick",
                        help="benchmark tier for the L7 lane: quick = smoke tier "
                             "(--bench-quick, fixed small counts), full = the "
                             "documented opt-in evidence scales (default: quick)")
    parser.add_argument("--asan-build-dir", default=os.environ.get("SICNU_ASAN_BUILD_DIR"),
                        help="separate ASan-instrumented build tree for the LS lane "
                             "(env SICNU_ASAN_BUILD_DIR); without it LS items are "
                             "reported not-built")
    parser.add_argument("--strict", action="store_true",
                        help="non-passing ANY item (incl. skipped/not-built) fails the run")
    args = parser.parse_args()

    if args.list:
        for lane in LANE_ORDER:
            spec = LANES[lane]
            opt = " (optional)" if spec.get("optional") else ""
            print(f"{lane} {spec['title']}{opt}: {spec['description']}")
            for item_spec in spec["items"]:
                label, name, kind = item_spec[:3]
                req = item_spec[4] if len(item_spec) > 4 else None
                tag = f" [requires {req}]" if req else ""
                print(f"    - {label}: {name} [{kind}]{tag}")
        return 0

    # Resolve the build-jobs default lazily (review P3-6): --list must not
    # abort on a malformed env pin, and an explicit flag that disagrees with
    # a pin is acknowledged on stderr instead of silently outranking it.
    if args.build_jobs is None:
        args.build_jobs = _default_build_jobs()
    elif os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL"):
        pin = _default_build_jobs()
        if args.build_jobs != pin:
            print(f"note: --build-jobs {args.build_jobs} overrides pinned "
                  f"CMAKE_BUILD_PARALLEL_LEVEL={pin}", file=sys.stderr)

    build_dir = Path(args.build_dir).resolve()
    if not (build_dir / "CMakeCache.txt").is_file():
        print(f"error: {build_dir} is not a configured CMake build tree", file=sys.stderr)
        return 2

    lanes = [part.strip() for part in args.lanes.split(",") if part.strip()]
    # --until used to filter through LANE_ORDER and drop any name that was
    # not in it, so a typo in --lanes failed closed only when --until was
    # absent. Reject unknown names before that filter.
    unknown = [lane for lane in lanes if lane not in LANES]
    if args.until and args.until not in LANE_ORDER:
        unknown.append(args.until)
    if unknown:
        print(f"error: unknown lane {', '.join(unknown)}", file=sys.stderr)
        return 2
    if args.until:
        upto = LANE_ORDER.index(args.until)
        requested = set(lanes) | {args.until}
        lanes = [lane for lane in LANE_ORDER
                 if LANE_ORDER.index(lane) <= upto and lane in requested]

    state_path = build_dir / "verification-ladder-state.json"
    state = load_state(state_path)
    try:
        repo_root = Path(__file__).resolve().parent.parent
        sha_probe = subprocess.run(["git", "rev-parse", "HEAD"], capture_output=True,
                                   text=True, timeout=15, cwd=repo_root)
        current_sha = sha_probe.stdout.strip() if sha_probe.returncode == 0 else "unknown"
    except (subprocess.TimeoutExpired, OSError):
        current_sha = "unknown"
    env = governed_env(build_dir)
    bench_out = Path(args.bench_out_dir) if args.bench_out_dir else build_dir / "benchmarks"
    bench_out.mkdir(parents=True, exist_ok=True)

    results = {
        "schema": SCHEMA,
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "build_dir": str(build_dir),
        "host": host_capabilities(),
        "lanes": {},
    }
    overall_ok = True
    # "Every lane green" is only evidence if something actually RAN. A ladder
    # pointed at an unbuilt tree produces not-built for every item; item-level
    # status stays honest, but the aggregate must not read "PASSED" for a run
    # that executed nothing.
    executed = 0
    resumed = 0
    planned = 0

    for lane in lanes:
        if lane not in LANES:
            print(f"error: unknown lane {lane}", file=sys.stderr)
            return 2
        spec = LANES[lane]
        lane_result = {"title": spec["title"], "items": []}
        lane_ok = True
        print(f"\n=== {lane} {spec['title']} — {spec['description']} ===")
        for item_spec in spec["items"]:
            label, name, kind, timeout_s = item_spec[:4]
            requires: dict | None = item_spec[4] if len(item_spec) > 4 else None
            timeout = timeout_s * args.timeout_scale
            item = {"lane": lane, "label": label, "name": name, "kind": kind,
                    "timeout_s": timeout}
            allowed, why = item_requirements_met(requires, results["host"])
            if not allowed:
                item.update(status="skipped",
                            detail=f"host capability: {why}")
                print(f"  [skipped] {label} ({why})")
                lane_result["items"].append(item)
                continue
            prior = state.get(f"{lane}:{label}")
            if args.resume and prior and prior.get("status") == "passed":
                # A recorded pass is reusable only when the identity recorded
                # for its item kind still matches. Missing identities (older
                # state files, or kinds that used to be unchecked) fail closed.
                asan_dir = Path(args.asan_build_dir).resolve() if args.asan_build_dir else None
                identity = item_identity(kind, build_dir, name, current_sha, asan_dir)
                prior_stale = (current_sha == "unknown" or identity is None
                               or prior.get("identity") != identity)
                if not prior_stale:
                    item.update(status="passed", note="resumed from state file",
                                elapsed_s=0.0)
                    print(f"  [resume-pass] {label}")
                    lane_result["items"].append(item)
                    continue

            if kind == "target":
                status, detail = build_target(build_dir, name, args.build_jobs,
                                              timeout)
                item.update(status=status, detail=detail[-2000:] if detail else "")
            elif kind == "asan-test":
                asan_dir = Path(args.asan_build_dir).resolve() if args.asan_build_dir else None
                binary = find_binary(asan_dir, name) if asan_dir else None
                if binary is None:
                    item.update(
                        status="not-built",
                        detail="no ASan build tree provided "
                               "(pass --asan-build-dir or set SICNU_ASAN_BUILD_DIR)"
                               if asan_dir is None else
                               f"{name} not compiled in {asan_dir}",
                    )
                else:
                    asan_env = dict(env)
                    asan_env.setdefault("ASAN_OPTIONS",
                                        "detect_leaks=1:abort_on_error=0")
                    status, detail, elapsed = run_executable(binary, asan_env,
                                                             timeout)
                    item.update(status=status, elapsed_s=round(elapsed, 1),
                                detail=detail[-2000:] if detail else "")
            elif kind in ("test", "bench"):
                binary = find_binary(build_dir, name)
                if binary is None:
                    item.update(status="not-built",
                                detail="executable missing from build tree (target never compiled)")
                else:
                    extra: list[str] = []
                    if kind == "bench":
                        extra = ["--out", str(bench_out / f"{name}.json")]
                        # D10: routine runs use the smoke tier (--bench-quick,
                        # fixed small counts, tier-labelled artifact); the
                        # documented full-scale tier stays opt-in evidence.
                        if args.bench_tier == "quick":
                            extra.append("--bench-quick")
                    status, detail, elapsed = run_executable(binary, env, timeout, extra)
                    item.update(status=status, elapsed_s=round(elapsed, 1),
                                detail=detail[-2000:] if detail else "")
            elif kind == "ctest":
                status, detail, elapsed = run_ctest(build_dir, name, args.ctest_jobs,
                                                    timeout, env)
                item.update(status=status, elapsed_s=round(elapsed, 1),
                            detail=detail[-2000:] if detail else "")
            if item["status"] in ("failed", "timeout"):
                lane_ok = False
            elif item["status"] in ("skipped", "not-built") and args.strict:
                lane_ok = False
            print(f"  [{item['status']}] {label} ({item.get('elapsed_s', '-')}s)")
            lane_result["items"].append(item)
            entry = {"status": item["status"]}
            asan_dir = Path(args.asan_build_dir).resolve() if args.asan_build_dir else None
            identity = item_identity(kind, build_dir, name, current_sha, asan_dir)
            if identity is not None:
                entry["identity"] = identity
            state[f"{lane}:{label}"] = entry
            # persist per item: an interrupted run still resumes, and a
            # recorded pass is never older than the last completed item
            state_path.write_text(json.dumps(state, indent=1))
        lane_result["status"] = "passed" if lane_ok else "attention"
        results["lanes"][lane] = lane_result
        if not lane_ok:
            overall_ok = False
            # Keep running later lanes: a broad picture beats a first abort;
            # the exit code reports the honest aggregate.

    state["last_run_utc"] = datetime.now(timezone.utc).isoformat()
    state_path.write_text(json.dumps(state, indent=1))

    results["finished_utc"] = datetime.now(timezone.utc).isoformat()

    for _lane, _lr in results["lanes"].items():
        for _item in _lr["items"]:
            planned += 1
            if _item["status"] == "passed":
                if _item.get("note") == "resumed from state file":
                    resumed += 1
                else:
                    executed += 1
    results["executed_items"] = executed
    results["resumed_items"] = resumed
    results["planned_items"] = planned
    if planned and executed == 0:
        overall_ok = False
        print("\nOVERALL NOTE: no item actually executed "
              f"({planned} planned, 0 executed, {resumed} resumed) — this run produced no "
              "new evidence and is not a pass.")

    results["overall"] = "passed" if overall_ok else "attention"
    if args.json:
        Path(args.json).write_text(json.dumps(results, indent=1))
        print(f"\nresults JSON: {args.json}")

    print(f"\nOVERALL: {results['overall'].upper()}")
    for lane, lr in results["lanes"].items():
        bad = [i for i in lr["items"] if i["status"] != "passed"]
        mark = "ok" if not bad else "ATTENTION"
        print(f"  {lane} {lr['title']}: {mark}"
              + (f" -> {[i['label'] + ':' + i['status'] for i in bad]}" if bad else ""))
    return 0 if overall_ok else 1


if __name__ == "__main__":
    sys.exit(main())
