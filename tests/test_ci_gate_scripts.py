#!/usr/bin/env python3
"""Regression tests for CI/gate script trustworthiness (#2955-#2957/#2967/#2975)."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "scripts"))
sys.path.insert(0, str(REPO / "scripts" / "dev"))

import verification_ladder  # noqa: E402


def _ctest_env():
    env = dict(os.environ)
    # ctest's own Python pins target the build runtime, while the
    # ctest executable on this host can be a Python wrapper needing
    # its own environment (the same hazard test_buildci_ocr_p1_2795
    # strips around verification_ladder).
    env.pop("PYTHONHOME", None)
    env.pop("PYTHONPATH", None)
    # Some development shells put a Python-wrapper ctest first on
    # PATH. Nested inside this test's pinned Python environment that
    # wrapper cannot import its own cmake module, so prefer the next
    # ctest implementation when the first one is such a wrapper.
    ctest_exe = shutil.which("ctest", path=env.get("PATH", ""))
    if ctest_exe:
        try:
            prefix = open(ctest_exe, "rb").read(200)
        except OSError:
            prefix = b""
        if prefix.startswith(b"#!") and b"python" in prefix.lower():
            filtered_path = os.pathsep.join(
                p for p in env.get("PATH", "").split(os.pathsep)
                if p and Path(p) != Path(ctest_exe).parent)
            if shutil.which("ctest", path=filtered_path):
                env["PATH"] = filtered_path
    return env


def _write_fast_fixture(build: Path):
    python = Path(sys.executable).as_posix()
    lines = []
    for name, label in (("one", "FAST"), ("two", "FAST"),
                        ("slow", "SLOW"), ("tail", "FAST")):
        lines.append(f'add_test([=[{name}]=] "{python}" "-c" "pass")')
        lines.append(f'set_tests_properties([=[{name}]=] PROPERTIES LABELS "{label}")')
    (build / "CTestTestfile.cmake").write_text("\n".join(lines) + "\n",
                                               encoding="utf-8")


class FastSuiteNumbering(unittest.TestCase):
    def test_tail_test_after_label_hole_is_executed(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            logs = Path(tmp) / "logs"
            build.mkdir()
            _write_fast_fixture(build)
            env = _ctest_env()
            proc = subprocess.run(
                [sys.executable, str(REPO / "scripts/dev/run_fast_suite.py"),
                 "--build-dir", str(build), "--chunk-size", "2",
                 "--max-chunk-minutes", "1", "--log-root", str(logs)],
                env=env, capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            summary = json.loads((logs / "summary.json").read_text(encoding="utf-8"))
            self.assertEqual(summary["test_count"], 3)
            self.assertEqual(summary["passed"], 3)
            self.assertTrue(summary["ctest_index_coverage"])
            tail_meta = json.loads((logs / "chunk-01.meta.json").read_text(encoding="utf-8"))
            self.assertEqual(tail_meta["numbers"], [4])
            self.assertEqual(tail_meta["names"], ["tail"])
            self.assertEqual(tail_meta["passed"], 1)

    def test_partial_chunk_selection_is_not_reported_as_full_coverage(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            logs = Path(tmp) / "logs"
            build.mkdir()
            _write_fast_fixture(build)
            env = _ctest_env()
            # 3 fast tests with chunk-size 2 -> chunks 0 and 1; executing
            # only chunk 0 must not be summarized as full index coverage.
            proc = subprocess.run(
                [sys.executable, str(REPO / "scripts/dev/run_fast_suite.py"),
                 "--build-dir", str(build), "--chunk-size", "2",
                 "--chunks", "0",
                 "--max-chunk-minutes", "1", "--log-root", str(logs)],
                env=env, capture_output=True, text=True, timeout=30)
            summary = json.loads((logs / "summary.json").read_text(encoding="utf-8"))
            self.assertFalse(summary["ctest_index_coverage"], proc.stdout + proc.stderr)
            self.assertEqual(summary["passed"], 2)


class FastSuiteLegacyMetaCoverage(unittest.TestCase):
    def test_legacy_dense_position_metas_fail_closed_without_stable_names(self):
        # Pre-#2956 metas carry no stable test identity. Their start/end are
        # positions in one historical filtered -N list; after the test or
        # label selection changes those positions can belong to different
        # tests, so aggregate-only must not borrow coverage from them.
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            logs = Path(tmp) / "logs"
            build.mkdir()
            logs.mkdir()
            _write_fast_fixture(build)
            for chunk, start, end in ((0, 1, 2), (1, 3, 3)):
                meta = {"chunk": chunk, "start": start, "end": end,
                        "total": end - start + 1, "passed": end - start + 1,
                        "failed": 0, "skipped": 0, "not_run": 0, "killed": 0,
                        "exit": 0, "wall_sec": 0.1, "failures": []}
                (logs / f"chunk-{chunk:02d}.meta.json").write_text(
                    json.dumps(meta) + "\n", encoding="utf-8")
            env = _ctest_env()
            proc = subprocess.run(
                [sys.executable, str(REPO / "scripts/dev/run_fast_suite.py"),
                 "--build-dir", str(build), "--chunk-size", "2",
                 "--aggregate-only", "--log-root", str(logs)],
                env=env, capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            summary = json.loads((logs / "summary.json").read_text(encoding="utf-8"))
            self.assertFalse(summary["ctest_index_coverage"],
                             proc.stdout + proc.stderr)

    def test_index_only_metas_do_not_credit_coverage_after_selection_changes(self):
        # Even newer pre-name metas only prove that positions/indices ran in
        # some historical discovery list. If those numbers happen to match the
        # current list, they still do not prove the same tests ran.
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            logs = Path(tmp) / "logs"
            build.mkdir()
            logs.mkdir()
            _write_fast_fixture(build)
            meta = {"chunk": 0, "start": 1, "end": 4,
                    "numbers": [1, 2, 4], "total": 3, "passed": 3,
                    "failed": 0, "skipped": 0, "not_run": 0, "killed": 0,
                    "exit": 0, "wall_sec": 0.1, "failures": []}
            (logs / "chunk-00.meta.json").write_text(
                json.dumps(meta) + "\n", encoding="utf-8")
            env = _ctest_env()
            proc = subprocess.run(
                [sys.executable, str(REPO / "scripts/dev/run_fast_suite.py"),
                 "--build-dir", str(build), "--chunk-size", "2",
                 "--aggregate-only", "--log-root", str(logs)],
                env=env, capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            summary = json.loads((logs / "summary.json").read_text(encoding="utf-8"))
            self.assertFalse(summary["ctest_index_coverage"],
                             proc.stdout + proc.stderr)


class VerificationLadderIdentity(unittest.TestCase):
    def test_bare_add_test_executable_dependency_is_registered(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            source = Path(tmp) / "source"
            (build).mkdir()
            (source / "tests").mkdir(parents=True)
            (source / "tests" / "runner.py").write_text("# fixture\n", encoding="utf-8")
            exe = build / "cli_fixture"
            data = build / "fixture.db"
            exe.write_bytes(b"fake executable")
            exe.chmod(0o755)
            data.write_bytes(b"not executable")
            (build / "CTestTestfile.cmake").write_text(
                f"# Source directory: {source}\n"
                f'add_test([=[cli]=] "{sys.executable}" "runner.py" "{exe}" "{data}")\n',
                encoding="utf-8")
            self.assertEqual(verification_ladder._registered_test_binaries(build),
                             [exe.resolve()])
            before = verification_ladder.ctest_registration_identity(build, "sha")
            stat = exe.stat()
            os.utime(exe, ns=(stat.st_atime_ns, stat.st_mtime_ns + 1_000_000))
            after = verification_ladder.ctest_registration_identity(build, "sha")
            self.assertNotEqual(before, after)

    def test_closing_paren_inside_build_path_does_not_truncate_add_test(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build)tree"
            build.mkdir()
            exe = build / "cli_fixture"
            exe.write_bytes(b"fake executable")
            exe.chmod(0o755)
            (build / "CTestTestfile.cmake").write_text(
                f'add_test([=[cli]=] "{sys.executable}" "-c" "pass" "{exe}")\n',
                encoding="utf-8")
            self.assertEqual(verification_ladder._registered_test_binaries(build),
                             [exe.resolve()])
            invocations = list(verification_ladder._iter_add_test_invocations(
                'add_test([=[na)me]=] "x" "y")'))
            self.assertEqual(len(invocations), 1)
            self.assertIn('"y"', invocations[0])

    def test_comment_with_unmatched_add_test_does_not_hide_registrations(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            build.mkdir()
            exe = build / "cli_fixture"
            exe.write_bytes(b"fake executable")
            exe.chmod(0o755)
            (build / "CTestTestfile.cmake").write_text(
                "# CMake generated Testfile\n"
                "# Build directory: /tmp/hypothetical-add_test( tree\n"
                f'add_test([=[cli]=] "{sys.executable}" "-c" "pass" "{exe}")\n'
                f'add_test([=[cli2]=] "{sys.executable}" "-c" "pass" "{exe}")\n',
                encoding="utf-8")
            self.assertEqual(verification_ladder._registered_test_binaries(build),
                             [exe.resolve()])
            invocations = list(verification_ladder._iter_add_test_invocations(
                '# comment mentioning add_test( unterminated\n'
                'add_test([=[one]=] "x")\n'
                'add_test([=[two]=] "y")\n'))
            self.assertEqual(len(invocations), 2)
            # `#` inside quoted or bracketed arguments is literal, not a comment.
            bracketed = list(verification_ladder._iter_add_test_invocations(
                'add_test([=[na#me]=] "x#y")'))
            self.assertEqual(len(bracketed), 1)
            self.assertIn('"x#y"', bracketed[0])


class PosixScannerOwnership(unittest.TestCase):
    def test_implicit_helper_source_is_not_misclassified_as_windows_gated(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "tests"
            root.mkdir()
            (root / "test_posix_implicit.cpp").write_text(
                "#include <unistd.h>\nint main() { return getpid() == 0; }\n",
                encoding="utf-8")
            cmake = root / "CMakeLists.txt"
            cmake.write_text("sicnu_add_dialog_test(test_posix_implicit)\n",
                             encoding="utf-8")
            proc = subprocess.run(
                [sys.executable, str(REPO / "scripts/dev/scan_posix_in_tests.py"),
                 "--root", str(root), "--cmake", str(cmake)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)
            self.assertIn("UNCONDITIONAL\ttest_posix_implicit.cpp", proc.stdout)
            self.assertNotIn("windows-gated target (NOT WIN32)\ttest_posix_implicit.cpp",
                             proc.stdout)


class LocalGateAssertions(unittest.TestCase):
    def test_model_lifecycle_without_locked_node_modules_is_skipped_not_failed(self):
        # Since the local-gate-green review round the gate RUNS the lifecycle
        # test whenever the file exists; an unmet prerequisite is reported by
        # the test's own "# SKIP reason=prerequisite-unmet" marker and the gate
        # summarises it as "skipped" — never "not-executed" (that word is now
        # reserved for the file-missing case) and never a failure.
        if not shutil.which("bash"):
            self.skipTest("bash unavailable")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "scripts").mkdir()
            (root / "pi/test").mkdir(parents=True)
            (root / "pi/product-runtime/test").mkdir(parents=True)
            (root / "bin").mkdir()
            shutil.copy2(REPO / "scripts/local-gate.sh", root / "scripts/local-gate.sh")
            (root / "pi/test/basic.test.mjs").write_text("// fixture\n", encoding="utf-8")
            (root / "pi/product-runtime/test/model-runtime-lifecycle.test.mjs").write_text(
                "// fixture\n", encoding="utf-8")
            # Mirrors the shipped lifecycle test's unmet-prerequisite contract:
            # marker line + exit 0.
            fake_node = root / "bin/node"
            fake_node.write_text(
                "#!/bin/sh\n"
                "echo '# SKIP reason=prerequisite-unmet var=SICNU_TEST_PI_NODE_MODULES'\n"
                "echo 'ℹ tests 1'\nexit 0\n", encoding="utf-8")
            fake_node.chmod(0o755)
            env = dict(os.environ)
            env["PATH"] = str(root / "bin") + os.pathsep + env.get("PATH", "")
            env.pop("SICNU_TEST_PI_NODE_MODULES", None)
            proc = subprocess.run(
                ["bash", "scripts/local-gate.sh", "--fast",
                 "--skip", "configure,build,ctest,translations,words,github"],
                cwd=root, env=env, capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            self.assertIn("model-runtime-lifecycle: skipped", proc.stdout)
            # Not the file-missing wording, not a failure — both are the gate's
            # current strings (scripts/local-gate.sh step 4).
            self.assertNotIn("not-executed: model-runtime-lifecycle", proc.stdout)
            self.assertNotIn("model-runtime-lifecycle: FAIL", proc.stdout)

    def test_github_zero_diff_fails_closed_without_origin_master(self):
        if not shutil.which("git") or not shutil.which("bash"):
            self.skipTest("git/bash unavailable")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "scripts").mkdir()
            (root / ".github").mkdir()
            shutil.copy2(REPO / "scripts/local-gate.sh", root / "scripts/local-gate.sh")
            subprocess.run(["git", "init", "-q"], cwd=root, check=True)
            subprocess.run(["git", "config", "user.email", "gate@example.invalid"],
                           cwd=root, check=True)
            subprocess.run(["git", "config", "user.name", "Gate Test"],
                           cwd=root, check=True)
            (root / "README").write_text("fixture\n", encoding="utf-8")
            subprocess.run(["git", "add", "README"], cwd=root, check=True)
            subprocess.run(["git", "commit", "-q", "-m", "init"], cwd=root, check=True)
            proc = subprocess.run(
                ["bash", "scripts/local-gate.sh", "--fast",
                 "--skip", "configure,build,ctest,node,translations,words"],
                cwd=root, capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 1, proc.stdout + proc.stderr)
            self.assertIn("origin/master is unavailable", proc.stdout)
            self.assertIn("github", proc.stdout)


class PlatformTierAudit(unittest.TestCase):
    def _write_audit_root(self, root: Path, drop_from: str = ""):
        target = "test_tier_fixture"
        members = f"{target} test_other"
        (root / "tests").mkdir(parents=True)
        (root / "tests" / "CMakeLists.txt").write_text(
            f"sicnu_add_platform_tier_alias({target})\n"
            f"add_executable({target} x.cpp)\n"
            "sicnu_add_platform_tier_alias(test_other)\n"
            "add_executable(test_other y.cpp)\n",
            encoding="utf-8")
        (root / "scripts/ci").mkdir(parents=True)
        (root / ".github/workflows").mkdir(parents=True)
        ps1_members = members if drop_from != "ps1" else "test_other"
        (root / "scripts/ci/run_test_tier.ps1").write_text(
            f"$Targets = '{ps1_members}'\n", encoding="utf-8")
        (root / "scripts/ci/run_test_tier.sh").write_text(
            f'TARGETS="{members}"\n', encoding="utf-8")
        (root / ".github/workflows/platform-tests-optin.yml").write_text(
            f"targets:\n  default: '{members}'\n", encoding="utf-8")
        (root / ".github/workflows/ci.yml").write_text(
            f"cmake --build build-mac --parallel 2 --target {members} install\n",
            encoding="utf-8")

    def test_registered_target_dropped_from_one_driver_is_a_strict_gap(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._write_audit_root(root, drop_from="ps1")
            proc = subprocess.run(
                [sys.executable, str(REPO / "scripts/ci/audit_labels.py"), "--strict",
                 "--root", str(root)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 2, proc.stdout + proc.stderr)
            self.assertIn("INCONSISTENT: test_tier_fixture missing from run_test_tier.ps1",
                          proc.stdout)

    def test_consistent_synthetic_root_passes_strict(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._write_audit_root(root)
            proc = subprocess.run(
                [sys.executable, str(REPO / "scripts/ci/audit_labels.py"), "--strict",
                 "--root", str(root)],
                capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)

    def test_platform_tier_membership_sources_are_consistent(self):
        proc = subprocess.run(
            [sys.executable, str(REPO / "scripts/ci/audit_labels.py"), "--strict",
             "--root", str(REPO)],
            capture_output=True, text=True, timeout=30)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)


if __name__ == "__main__":
    unittest.main()
