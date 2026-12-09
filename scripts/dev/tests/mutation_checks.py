"""mutation_checks.py — prove the oracle tests fail when the guard is removed.

A test that never fails proves nothing. For each fail-closed behaviour this
driver copies scripts/dev to a scratch directory, applies one targeted
mutation that disables exactly one guard, runs the corresponding test class
against the mutated copy, and requires the run to FAIL. Then it re-runs the
class against the pristine copy and requires it to PASS.

Usage:
    python scripts/dev/tests/mutation_checks.py            # all mutations
    python scripts/dev/tests/mutation_checks.py --filter dirty
"""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

DEV_DIR = Path(__file__).resolve().parents[1]


@dataclass
class Mutation:
    name: str
    tool: str
    test_module: str
    test_class: str
    old: str
    new: str


MUTATIONS = [
    Mutation(
        name="dirty-master-refusal",
        tool="new_worktree.py",
        test_module="test_new_worktree.py",
        test_class="RefusalTest",
        old='''        if dirty:
            preview = "; ".join(dirty[:5]) + (" …" if len(dirty) > 5 else "")
            return _refuse(''',
        new='''        if False:
            preview = "; ".join(dirty[:5]) + (" …" if len(dirty) > 5 else "")
            return _refuse(''',
    ),
    Mutation(
        name="duplicate-branch-refusal",
        tool="new_worktree.py",
        test_module="test_new_worktree.py",
        test_class="RefusalTest",
        old='''    existing = _branch_exists(repo, args.branch)
    if existing:''',
        new='''    existing = _branch_exists(repo, args.branch)
    if False and existing:''',
    ),
    Mutation(
        name="existing-path-refusal",
        tool="new_worktree.py",
        test_module="test_new_worktree.py",
        test_class="RefusalTest",
        old='''    if target.exists():
        return _refuse(f"target path already exists: {target}")''',
        new='''    if False:
        return _refuse(f"target path already exists: {target}")''',
    ),
    Mutation(
        name="parallelism-clamp",
        tool="resource_guard.py",
        test_module="test_resource_guard.py",
        test_class="ParallelismClampTest",
        old='''    out = list(argv)
    changes: list[str] = []''',
        new='''    out = list(argv)
    changes: list[str] = []
    return out, changes''',
    ),
    Mutation(
        name="concurrent-write-refusal",
        tool="resource_guard.py",
        test_module="test_resource_guard.py",
        test_class="ConcurrencyTest",
        # Realistic defect: lock creation stops being exclusive (the
        # os.O_CREAT|O_EXCL / atomic os.link hand-off replaced by a plain
        # create-if-missing), so two writers can both "acquire".
        old='''            os.link(str(staged), str(lock_path))''',
        new='''            os.open(str(lock_path), os.O_CREAT | os.O_RDWR, 0o600)''',
    ),
    Mutation(
        name="stale-lock-safety",
        tool="resource_guard.py",
        test_module="test_resource_guard.py",
        test_class="LockLifecycleTest",
        # Realistic defect class: "every existing lock is stale" — i.e. no
        # staleness gating at all (neither the pid gate nor the age gate,
        # including the mtime fallback for unreadable records). The
        # live-holder test must catch that.
        old='''    holder = _read_holder(path)
    pid = holder.get("pid")
    if isinstance(pid, int) and pid_alive(pid):
        return False, holder
    age = _lock_age_seconds(path, holder)
    if age is None or age < stale_after:
        return False, holder
    return True, holder''',
        new='''    return True, _read_holder(path)''',
    ),
    Mutation(
        name="narrow-target-exact-match",
        tool="narrow_targets.py",
        test_module="test_narrow_targets.py",
        test_class="NarrowTargetsTest",
        # Realistic defect: the exact source-list index stops contributing
        # hits, so mappings silently degrade to weak/unwired and the
        # "build only what changed" contract is gone.
        old='''    for raw in paths:
        rel = raw
        strong_hits = list(by_rel.get(rel, []))''',
        new='''    for raw in paths:
        rel = raw
        strong_hits: list[str] = []''',
    ),
]


def run_class(copy_root: Path, mutation: Mutation) -> subprocess.CompletedProcess:
    env_dir = copy_root / "scripts" / "dev"
    tests_dir = env_dir / "tests"
    return subprocess.run(
        [sys.executable, "-m", "unittest",
         f"tests.{mutation.test_module[:-3]}.{mutation.test_class}"],
        cwd=str(env_dir), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace", timeout=600,
    )


def main(argv: list[str] | None = None) -> int:
    argv = list(argv or [])
    only = None
    if argv:
        if len(argv) != 2 or argv[0] != "--filter" or not argv[1]:
            print("usage: mutation_checks.py [--filter <substring>]", file=sys.stderr)
            return 2
        only = argv[1]

    results = []
    skipped = []
    matched = 0
    for mutation in MUTATIONS:
        if only and only not in mutation.name:
            continue
        matched += 1
        with tempfile.TemporaryDirectory(prefix="devtools-mutation-") as tmp:
            copy_root = Path(tmp) / "repo"
            shutil.copytree(DEV_DIR, copy_root / "scripts" / "dev")
            tool = copy_root / "scripts" / "dev" / mutation.tool
            text = tool.read_text(encoding="utf-8")
            if mutation.old not in text:
                print(f"SKIP {mutation.name}: pattern no longer matches {mutation.tool}")
                skipped.append(mutation.name)
                continue
            tool.write_text(text.replace(mutation.old, mutation.new, 1),
                            encoding="utf-8")
            compile_run = subprocess.run(
                [sys.executable, "-m", "py_compile", str(tool)],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, encoding="utf-8", errors="replace", timeout=60,
            )
            mutated_run = run_class(copy_root, mutation)
            # the pristine run uses the real tree, so it exercises the real guard
            pristine = subprocess.run(
                [sys.executable, "-m", "unittest",
                 f"tests.{mutation.test_module[:-3]}.{mutation.test_class}"],
                cwd=str(DEV_DIR), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, encoding="utf-8", errors="replace", timeout=600,
            )
            mutated_output = mutated_run.stdout or ""
            # A nonzero rc is not proof by itself: an import error, syntax
            # error, or undefined-name ERROR also exits nonzero without
            # demonstrating that an oracle assertion caught the defect. The
            # mutant must at least compile, and the targeted unittest run
            # must fail through a test failure/assertion rather than an
            # ERROR-level traceback.
            assertion_failure = ("FAIL:" in mutated_output
                                 or "AssertionError" in mutated_output)
            error_traceback = "ERROR:" in mutated_output
            failed_as_required = (compile_run.returncode == 0
                                  and mutated_run.returncode != 0
                                  and assertion_failure
                                  and not error_traceback)
            passed_pristine = pristine.returncode == 0
            verdict = "pass" if (failed_as_required and passed_pristine) else "FAIL"
            results.append((mutation.name, verdict))
            print(f"{verdict:4} {mutation.name}: compile rc={compile_run.returncode} "
                  f"(required 0), mutated rc={mutated_run.returncode} "
                  f"(required != 0 with FAIL/AssertionError and no ERROR), "
                  f"pristine rc={pristine.returncode} (required 0)")
            if compile_run.returncode != 0:
                compile_tail = "\n".join((compile_run.stderr or "").splitlines()[-4:])
                print("  py_compile tail:\n    " + compile_tail.replace("\n", "\n    "))
            if verdict == "FAIL":
                tail = "\n".join((mutated_run.stdout or "").splitlines()[-8:])
                print("  mutated-run tail:\n    " + tail.replace("\n", "\n    "))

    if matched == 0:
        print("no mutation matched", file=sys.stderr)
        return 2

    bad = [name for name, verdict in results if verdict != "pass"]
    print()
    print(f"mutation checks: {len(results) - len(bad)}/{len(results)} proved the "
          f"tests can fail; {len(skipped)} skipped")
    if bad:
        print("NOT PROVEN: " + ", ".join(bad))
    if skipped:
        print("SKIPPED (pattern drift; proof incomplete): " + ", ".join(skipped))
    if bad:
        return 1
    if skipped:
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
