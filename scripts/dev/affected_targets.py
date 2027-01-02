#!/usr/bin/env python3
"""affected_targets.py — derive the CMake targets affected by the current
changes, from the build tree's own records, for local-gate.sh's build step
(GOAL landing-verify-uncompiled-merges-202701, work package L3).

    targets = DEFAULT_CONSUMERS (constant kept in scripts/local-gate.sh)
            ∪ targets that compile a changed source/header

Sources of truth, per the track's autonomy defaults:
  * changed files: the same view as scripts/dev/check_source_pin_impact.py —
    `git status --porcelain` ∪ `git diff --name-only <ref>` (rename judged by
    its destination, quoted paths unquoted);
  * source file (.cpp/.cc/.cxx/.mm) → targets: compile_commands.json
    `file` → `output` → the `CMakeFiles/<target>.dir/` segment; a tests/
    source that compile_commands does not know (a test target registered
    after the last configure — the #3025/#3050 incident shape) falls back to
    the registration text itself: `sicnu_add_test(NAME)` / `sicnu_discover_tests(NAME)`
    / explicit `(qt_)add_executable` source lists in tests/**/CMakeLists.txt;
    a tests/ source NO target compiles fails the derivation (fail-closed);
  * header file (.h/.hh/.hpp/.hxx/.inl/.tpp) → targets: the reverse of
    `ninja -t deps` (dep path → object outputs → targets); a header absent
    from the deps view falls back to the same-named .cpp's targets and is
    reported as unresolved on stderr (exit stays 0);
  * every other changed file (docs, configs, scripts, data): not compiled by
    any target — reported only via --explain/--json.

Fail-closed: a missing/unreadable/unparseable compile_commands.json, an
unknown `output` shape, a failed `ninja -t deps`, or an unreadable/
constant-less gate script is a derivation error — non-zero exit with the
reason on stderr. The gate turns that into a build-step FAIL; it NEVER
silently falls back to the default list.

Output: one line, space-separated target names (stdout). --json for a
machine-readable document, --explain FILE|- for a per-file trace. Exit
codes: 0 derivation ok (possibly with zero derived targets) · 1 derivation
error. Runtime budget: one run ≤ 60 s (deps query capped at 30 s).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

SOURCE_EXTS = {".cpp", ".cc", ".cxx", ".mm"}
HEADER_EXTS = {".h", ".hh", ".hpp", ".hxx", ".inl", ".tpp"}
OUTPUT_TARGET_RULE = re.compile(r"CMakeFiles/([^/]+)\.dir/")
DEPS_BLOCK_RULE = re.compile(r"^(.+): #deps \d+")
DEPS_TIMEOUT_S = 30
LARGE_TARGET_HINT = 60
# CMake text parsing (same shapes as check_source_pin_impact.cmake_target_map):
# compile_commands.json only knows about CONFIGURED sources, so a test target
# registered since the last configure (the exact #3025/#3050 incident shape —
# a new test file that no build has ever seen) is invisible to it. The
# registration text itself is the fallback source of truth.
ADD_EXECUTABLE = re.compile(r"(?:^|[^\w])(?:qt_)?add_executable\s*\(")
CPP_TOKEN = re.compile(r"[A-Za-z0-9_./+-]+\.cpp\b")
SICNU_TEST_FN = re.compile(r"(?:^|[^\w])sicnu_(?:add_[a-z0-9_]*test[a-z0-9_]*|discover_tests)\s*\(")


def die(reason: str):
    print(f"affected-targets: ERROR: {reason}", file=sys.stderr)
    sys.exit(1)


def git(*args: str, cwd: Path) -> str:
    out = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)
    if out.returncode != 0:
        die(f"git {' '.join(args)} failed: {out.stderr.strip()}")
    return out.stdout


def changed_files(root: Path, diff_ref: str | None) -> dict[str, str]:
    """Same view as check_source_pin_impact.changed_files, plus per-path
    origin (status/diff) for --explain. One refinement the pin checker does
    not need: porcelain collapses a fully untracked directory into one
    ``?? dir/`` entry — expand it, because a fresh untracked source file
    under it is exactly the shape a new test target arrives in."""
    out: dict[str, str] = {}
    for line in git("status", "--porcelain", cwd=root).splitlines():
        raw = line[3:]
        path = raw.strip().split(" -> ", 1)[-1].strip().strip('"')
        if not path:
            continue
        if path.endswith("/"):
            base = root / path
            for contained in sorted(base.rglob("*")):
                if contained.is_file() and ".git" not in contained.relative_to(root).parts:
                    out[contained.relative_to(root).as_posix()] = "status"
            out.setdefault(path, "status")  # keep the directory entry for --explain
        else:
            out[path] = "status"
    if diff_ref:
        for line in git("diff", "--name-only", diff_ref, cwd=root).splitlines():
            path = line.strip().split(" -> ", 1)[-1].strip().strip('"')
            if path:
                out.setdefault(path, "diff")
    return out


def load_compile_commands(build_dir: Path) -> tuple[dict[str, set[str]], dict[str, set[str]]]:
    """compile_commands.json → (file→targets, output→targets).

    Paths are normalized exactly as recorded (absolute in a CMake/Ninja
    tree); callers resolve lookups against the same normalization.
    Fails closed on missing file, unparsable JSON, empty document, or any
    record whose `output` does not name a CMakeFiles/<target>.dir/ object.
    """
    path = build_dir / "compile_commands.json"
    if not path.is_file():
        die(f"compile_commands.json not found at {path} (build tree configured?)")
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        die(f"compile_commands.json at {path} cannot be read/parsed: {exc}")
    if not isinstance(doc, list) or not doc:
        die("compile_commands.json parsed but is empty or not a list")
    by_file: dict[str, set[str]] = {}
    by_output: dict[str, set[str]] = {}
    unknown: list[str] = []
    for entry in doc:
        if not isinstance(entry, dict):
            die("compile_commands.json has a non-object entry")
        output = entry.get("output") or ""
        match = OUTPUT_TARGET_RULE.search(output)
        if not match:
            unknown.append(output or "<no output field>")
            continue
        target = match.group(1)
        source = os.path.normpath(entry.get("file") or "")
        output_norm = os.path.normpath(output)
        if source:
            by_file.setdefault(source, set()).add(target)
        by_output.setdefault(output_norm, set()).add(target)
    if unknown:
        shown = "; ".join(unknown[:3])
        die(f"{len(unknown)} compile_commands.json record(s) do not match the "
            f"CMakeFiles/<target>.dir/ output rule (first: {shown}); the "
            "target-name derivation would guess — refusing")
    if not by_file:
        die("compile_commands.json yielded no source→target records")
    return by_file, by_output


def cmake_stem_map(root: Path) -> dict[str, set[str]]:
    """tests/**/CMakeLists.txt registration text → stem → targets.

    Two registration shapes, mirroring check_source_pin_impact's parsing:
      * ``sicnu_add_test(NAME …)`` / ``sicnu_discover_tests(NAME …)`` compile
        ``NAME.cpp`` (qt_add_executable(${NAME} ${NAME}.cpp) in the wrapper);
      * explicit ``(qt_)add_executable(<target> … <src>.cpp …)`` lists.
    Parameterized names (``${…}``) are skipped — their stem IS the target and
    the compile_commands path covers configured instances anyway.
    """
    out: dict[str, set[str]] = {}
    tests_dir = root / "tests"
    if not tests_dir.is_dir():
        return out
    for cm in sorted(tests_dir.rglob("CMakeLists.txt")):
        text = cm.read_text(encoding="utf-8", errors="replace")
        for pattern, name_index in ((SICNU_TEST_FN, 0), (ADD_EXECUTABLE, None)):
            for m in pattern.finditer(text):
                if text[max(0, m.start() - 9):m.start()].endswith(("function(", "macro(")):
                    continue  # the helper's own definition, not a registration
                i, depth = m.end(), 1
                while i < len(text) and depth:
                    if text[i] == "(":
                        depth += 1
                    elif text[i] == ")":
                        depth -= 1
                    i += 1
                body = text[m.end():i - 1]
                tokens = body.replace("\n", " ").split()
                if pattern is SICNU_TEST_FN:
                    if tokens and "$" not in tokens[0]:
                        stem = Path(tokens[0]).stem
                        out.setdefault(stem, set()).add(tokens[0])
                    continue
                if not tokens or "$" in tokens[0]:
                    continue
                target = tokens[0]
                for src in CPP_TOKEN.findall(body):
                    stem = src.rsplit("/", 1)[-1][:-4]
                    if "$" not in src:
                        out.setdefault(stem, set()).add(target)
    return out


def load_dep_map(build_dir: Path) -> dict[str, set[str]]:
    """`ninja -t deps` → dep path (normalized abs) → object-output paths (abs).

    Pure reverse map: every dep line of a block adds THAT block's output to
    the dep's entry. A review of the first draft caught it recording the
    (always empty) block-local set instead — a map with the right keys and
    no values, which silently degraded every header to the same-name-.cpp
    fallback (found by cross-checking a header known to sit in the deps log
    against owners==0, R1).
    """
    ninja = shutil.which("ninja")
    if ninja is None:
        die("ninja not found on PATH — the header reverse-dependency view "
            "(ninja -t deps) is unavailable")
    try:
        out = subprocess.run([ninja, "-t", "deps"], cwd=build_dir, capture_output=True,
                             text=True, timeout=DEPS_TIMEOUT_S)
    except subprocess.TimeoutExpired:
        die(f"ninja -t deps exceeded the {DEPS_TIMEOUT_S}s budget in {build_dir}")
    if out.returncode != 0:
        die(f"ninja -t deps failed in {build_dir} (exit {out.returncode}): "
            f"{out.stderr.strip()[:200]}")
    build_abs = str(build_dir.resolve())
    dep_map: dict[str, set[str]] = {}
    current_output: str | None = None
    for line in out.stdout.splitlines():
        block = DEPS_BLOCK_RULE.match(line)
        if block:
            output = block.group(1)
            if not os.path.isabs(output):
                output = os.path.join(build_abs, output)
            current_output = os.path.normpath(output)
            continue
        if current_output is None:
            continue
        dep = line.strip()
        if not dep:
            current_output = None
            continue
        dep = dep.replace("\\ ", " ")  # ninja escapes spaces in paths
        if not os.path.isabs(dep):
            dep = os.path.join(build_abs, dep)
        dep_map.setdefault(os.path.normpath(dep), set()).add(current_output)
    return dep_map


def default_consumers(gate_script: Path) -> list[str]:
    """Parse the DEFAULT_CONSUMERS constant out of scripts/local-gate.sh —
    the gate script stays the single source of the list (autonomy default 1)."""
    try:
        text = gate_script.read_text(encoding="utf-8")
    except OSError as exc:
        die(f"gate script {gate_script} unreadable: {exc}")
    match = re.search(r'^[ \t]*DEFAULT_CONSUMERS="([^"]*)"[ \t]*$', text, re.M)
    if not match:
        die(f"gate script {gate_script} has no DEFAULT_CONSUMERS constant; "
            "cannot compose the affected-target list")
    names = match.group(1).split()
    if not names:
        die(f"gate script {gate_script} defines an empty DEFAULT_CONSUMERS list")
    return names


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Derive the build targets affected by current changes "
                    "(default gate consumers ∪ targets compiling changed files).")
    ap.add_argument("--build", default=".build/linux-dev",
                    help="configured build tree (compile_commands.json + ninja deps)")
    ap.add_argument("--base", dest="diff_ref", default=None,
                    help="diff base ref; union with working-tree changes")
    ap.add_argument("--since", dest="diff_ref", default=None,
                    help="alias of --base (changes since this commit)")
    ap.add_argument("--root", default=None, help="repo root (default: git toplevel)")
    ap.add_argument("--gate-script", default=None,
                    help="local-gate.sh holding the DEFAULT_CONSUMERS constant "
                         "(default: <root>/scripts/local-gate.sh)")
    ap.add_argument("--explain", metavar="FILE", default=None,
                    help="write a per-file mapping trace to FILE ('-' = stdout)")
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    args = ap.parse_args()

    root = Path(args.root) if args.root else Path(
        git("rev-parse", "--show-toplevel", cwd=Path.cwd()).strip())
    build_dir = Path(args.build)
    if not build_dir.is_absolute():
        build_dir = root / build_dir
    gate_script = (Path(args.gate_script) if args.gate_script
                   else root / "scripts" / "local-gate.sh")

    consumers = default_consumers(gate_script)
    by_file, by_output = load_compile_commands(build_dir)
    stem_map = cmake_stem_map(root)

    changed = changed_files(root, args.diff_ref)
    dep_map: dict[str, set[str]] = {}
    if any(Path(p).suffix.lower() in HEADER_EXTS for p in changed):
        dep_map = load_dep_map(build_dir)

    derived: dict[str, set[str]] = {}
    traces: list[dict] = []
    unresolved: list[str] = []
    unresolved_in_deps: list[str] = []
    unmapped_tests: list[str] = []
    unmapped_sources: list[str] = []
    for rel in sorted(changed):
        suffix = Path(rel).suffix.lower()
        abs_path = os.path.normpath(str(root / rel))
        note = changed[rel]
        if suffix in SOURCE_EXTS:
            targets = sorted(by_file.get(abs_path, set()))
            if targets:
                how = "compile_commands"
                derived[rel] = set(targets)
            elif rel.startswith("tests/") and Path(rel).stem in stem_map:
                # registered but never configured (new test target): the
                # registration text is the only source that knows it
                targets = sorted(stem_map[Path(rel).stem])
                how = "cmake-text(new-target-not-yet-configured)"
                derived[rel] = set(targets)
            elif rel.startswith("tests/"):
                how = "unmapped(no-compile_commands,no-cmake-registration)"
                unmapped_tests.append(rel)
            elif not Path(abs_path).exists():
                how = "deleted(not-in-compile_commands)"
            else:
                # A live source no configured target compiles: the shape of
                # a post-configure new file / rename (review #2 R2-02). The
                # gate must not silently pass without building it.
                how = "unmapped(no-compile_commands)"
                unmapped_sources.append(rel)
            traces.append({"file": rel, "kind": "source", "how": how,
                           "targets": targets, "origin": note})
        elif suffix in HEADER_EXTS:
            outputs = dep_map.get(abs_path, set())
            targets: set[str] = set()
            for output in outputs:
                targets |= by_output.get(output, set())
            if targets:
                how = "ninja-deps"
                derived[rel] = targets
            else:
                unresolved_in_deps.append(rel)
                stem = Path(rel).stem
                for ext in (".cpp", ".cc", ".cxx"):
                    sibling = by_file.get(
                        os.path.normpath(str(root / (Path(rel).parent / (stem + ext)))), set())
                    if sibling:
                        targets = sibling
                        how = "same-name-cpp(unresolved-in-deps)"
                        derived[rel] = set(targets)
                        break
                else:
                    how = "unresolved(no-deps-entry,no-same-name-cpp)"
                    unresolved.append(rel)
            traces.append({"file": rel, "kind": "header", "how": how,
                           "targets": sorted(targets), "origin": note})
        else:
            traces.append({"file": rel, "kind": "non-compiled", "how": "no-target",
                           "targets": [], "origin": note})

    all_targets = set(consumers)
    for ts in derived.values():
        all_targets |= ts
    ordered = sorted(all_targets)

    # Per the autonomy defaults: a header the deps view cannot resolve is
    # LISTED even when the same-name .cpp fallback covered it — the fallback
    # is best-effort, and the review must see which lookups guessed.
    if unresolved_in_deps:
        print("affected-targets: headers not in ninja deps (target via same-name .cpp): "
              + ", ".join(unresolved_in_deps), file=sys.stderr)
    if unresolved:
        print("affected-targets: unresolved headers (no deps entry, no same-name cpp): "
              + ", ".join(unresolved), file=sys.stderr)
    if unmapped_tests or unmapped_sources:
        # A changed source that no configured target compiles is the
        # #3025/#3050 incident shape — fail closed, never silently skip.
        if unmapped_tests:
            print("affected-targets: ERROR: changed test source(s) compiled by NO target "
                  "(unregistered or never configured): " + ", ".join(unmapped_tests),
                  file=sys.stderr)
        if unmapped_sources:
            print("affected-targets: ERROR: changed source(s) compiled by NO configured "
                  "target (new file / rename since the last configure — reconfigure "
                  "or register): " + ", ".join(unmapped_sources), file=sys.stderr)
        sys.exit(1)
    if len(ordered) > LARGE_TARGET_HINT:
        print(f"affected-targets: {len(ordered)} targets exceed {LARGE_TARGET_HINT} — "
              "building all of them as derived (size hint, not a failure)", file=sys.stderr)

    if args.explain:
        lines = [f"{t['kind']:12s} {t['file']}  ->  {' '.join(t['targets']) or '(none)'}"
                 f"   [{t['how']}; {t['origin']}]" for t in traces]
        lines.append(f"targets ({len(ordered)}): {' '.join(ordered)}")
        blob = "\n".join(lines) + "\n"
        if args.explain == "-":
            sys.stdout.write(blob)
        else:
            Path(args.explain).write_text(blob, encoding="utf-8")

    if args.json:
        print(json.dumps({
            "targets": ordered,
            "default_consumers": sorted(consumers),
            "derived_targets": sorted(t for ts in derived.values() for t in ts),
            "unresolved": unresolved,
            "unresolved_in_deps": unresolved_in_deps,
            "unmapped_tests": unmapped_tests,
            "unmapped_sources": unmapped_sources,
            "files": traces,
        }, indent=1))
    else:
        print(" ".join(ordered))
    return 0


if __name__ == "__main__":
    sys.exit(main())
