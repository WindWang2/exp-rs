#!/usr/bin/env python3
"""check_source_pin_impact.py — derive source-pin impact from the tests themselves.

GOAL-02 work package D (防复发): this repository keeps recurring on the same
failure shape — a test pins a source contract as a string literal inside a
checked-in file, a later (intentional) PR rewrites that file, and the pin goes
red while its owning track is already merged (#3016 x2, #3019 x4, this track's
cases 1/5/6/7). The cure that needs no hand-maintained registry:

  * scan every ``tests/**/*.cpp`` for string literals that look like
    repository-relative file paths (``src/…``, ``scripts/…``, ``cmake/…``, …)
    → the pinned-file → pinning-test-source map, derived at run time;
  * intersect the changed files (working tree, plus everything committed
    since ``--diff <ref>`` when given) with the pinned set;
  * resolve every pinning test source to its ctest names. The registry comes
    from ``ctest -N --show-only=json-v1``: each discovered Catch2 case carries
    the owning executable in ``command[0]`` — so names resolve whether or not
    the binary was registered with a TEST_PREFIX (the static lanes carry none),
    and a source compiled into another target (secondary TU) is attributed via
    the ``add_executable`` source lists in tests/**/CMakeLists.txt.

Every pinning test source lands in exactly one bucket, so a gap is loud:

  RESOLVED    ctest names exist — they are the tests that must run.
  NOT_BUILT   the binary is registered but not built in this tree; its
              ``<target>_NOT_BUILT`` placeholder stands in (fail-closed).
  UNMAPPED    no target / registry entry — reported, and in --tests mode it
              fails the run: a pin that cannot be executed is a gap, not a
              pass.

Modes / exit codes
  default     human report on stdout; exit 1 when any changed file is pinned
              (impact exists — run the listed tests), exit 4 when the
              selection is too large for one command line, else 0.
  --tests     stdout = one ctest -R alternation fragment covering every
              RESOLVED name and NOT_BUILT placeholder; stderr = the report.
              exit 0 = fragment usable (possibly empty: no impact);
              exit 3 = UNMAPPED pinning source(s); exit 4 = selection too
              large for one command line (targets listed); any other
              non-zero = checker failure. Never both a fragment and a
              non-zero exit.

Known limitation (accepted, by GOAL scope): needles built by concatenation or
from variables, and pins living in non-C++ tests (``tests/*.py``, ``*.sh``),
are invisible to a C++ literal scan.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

# String literals that look like repo-relative paths under these roots are
# treated as source pins, restricted to file types a test plausibly pins.
PINNED_ROOTS = (
    "src", "scripts", "cmake", "tests", "data", "docs", "resources",
    "tools", "models", "external", "pi",
)
PINNED_EXT = (
    "cpp", "cc", "h", "hpp", "py", "cmake", "json", "sh", "qss",
    "ts", "ui", "md", "txt", "in", "xml", "yaml", "yml",
)
# Normal double-quoted strings only. The inner alternation must be
# NON-capturing: a capturing group under a star keeps just its last
# single-character iteration, and the literal would shrink to one char.
STRING_LIT = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
PINNED_PATH = re.compile(
    r"^/?(?:%s)/[A-Za-z0-9][A-Za-z0-9_./+-]*\.(?:%s)$"
    % ("|".join(re.escape(r) for r in PINNED_ROOTS),
       "|".join(re.escape(e) for e in PINNED_EXT))
)
COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
# An #include line names a header the test COMPILES against, not a
# contract it pins as text: 668 of 2535 (source, file) pairs on this tree
# were include-only, and one widely included header alone produced a
# 144 KB fragment (over Linux MAX_ARG_STRLEN) plus ~178 NOT_BUILT
# placeholders for any edit to it (adversarial review #1).
INCLUDE_LINE = re.compile(r"(?m)^[ \t]*#[ \t]*include\b[^\n]*")

ADD_EXECUTABLE = re.compile(r"(?:^|[^\w])(?:qt_)?add_executable\s*\(")
CPP_TOKEN = re.compile(r"[A-Za-z0-9_./+-]+\.cpp\b")
# CMake's regex engine: only these need a backslash to read as literals.
REGEX_SPECIAL = set("\\.^$*+?()[]{}|")
# Headroom under Linux MAX_ARG_STRLEN (131072) for the single ctest -R argv.
FRAGMENT_MAX_BYTES = 100_000


def regex_escape(name: str) -> str:
    return "".join("\\" + ch if ch in REGEX_SPECIAL else ch for ch in name)


def git(*args: str, cwd: Path) -> str:
    out = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)
    if out.returncode != 0:
        raise SystemExit(f"git {' '.join(args)} failed: {out.stderr.strip()}")
    return out.stdout


def changed_files(root: Path, diff_ref: str | None) -> set[str]:
    """Working-tree changes, UNIONED with everything committed since
    ``diff_ref`` when one is given. A committed change is still a change:
    #3016/#3019 shaped drift is found after the commit, so a status-only view
    would switch the check off exactly when the gate runs (review #2)."""
    # porcelain: XY<space><path> (XY = two status chars)
    lines = [line[3:] for line in git("status", "--porcelain", cwd=root).splitlines()]
    if diff_ref:
        lines += git("diff", "--name-only", diff_ref, cwd=root).splitlines()
    files = set()
    for raw in lines:
        # renames: `old -> new` — judge the destination; unquote each side
        path = raw.strip().split(" -> ", 1)[-1].strip().strip('"')
        if path:
            files.add(path)
    return files


def pinned_paths_in(source: str) -> set[str]:
    text = COMMENT.sub(" ", source)
    text = INCLUDE_LINE.sub(" ", text)
    hits = set()
    for match in STRING_LIT.finditer(text):
        literal = match.group(1)
        if PINNED_PATH.match(literal):
            hits.add(literal.lstrip("/"))
    return hits


def derive_pin_map(root: Path) -> tuple[dict[str, set[str]], list[str]]:
    """tests/**/*.cpp → (pinned file → pinning test sources, all test sources)."""
    pin_map: dict[str, set[str]] = {}
    test_sources: list[str] = []
    for tf in sorted((root / "tests").rglob("*.cpp")):
        rel = tf.relative_to(root).as_posix()
        test_sources.append(rel)
        try:
            text = tf.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for hit in pinned_paths_in(text):
            pin_map.setdefault(hit, set()).add(rel)
    return pin_map, test_sources


def cmake_target_map(cmake_dir: Path, test_stems: set[str]) -> dict[str, set[str]]:
    """tests/**/CMakeLists.txt: every explicit ``<x>.cpp`` listed in
    ``add_executable(<target> …)`` maps stem(x) → target. Function bodies
    (``${NAME}`` targets) are skipped — there the stem IS the target."""
    out: dict[str, set[str]] = {}
    for cm in sorted(cmake_dir.rglob("CMakeLists.txt")):
        text = cm.read_text(encoding="utf-8", errors="replace")
        for m in ADD_EXECUTABLE.finditer(text):
            i, depth = m.end(), 1
            while i < len(text) and depth:
                if text[i] == "(":
                    depth += 1
                elif text[i] == ")":
                    depth -= 1
                i += 1
            body = text[m.end():i - 1]
            tokens = body.split()
            if not tokens:
                continue
            target = tokens[0]
            if "$" in target:
                continue
            for src in CPP_TOKEN.findall(body):
                if "$" in src:
                    continue
                stem = src.rsplit("/", 1)[-1][:-4]
                if stem != target and stem in test_stems:
                    out.setdefault(stem, set()).add(target)
    return out


@dataclass
class Registry:
    names: list[str] = field(default_factory=list)
    by_exe: dict[str, list[str]] = field(default_factory=dict)
    not_built: set[str] = field(default_factory=set)


def parse_registry(doc: dict) -> Registry:
    """``ctest --show-only=json-v1`` document → names grouped by owning exe."""
    reg = Registry()
    for test in doc.get("tests", []):
        name = test.get("name", "")
        reg.names.append(name)
        cmd = test.get("command") or []
        if cmd and "/" in cmd[0]:
            reg.by_exe.setdefault(cmd[0].rsplit("/", 1)[-1], []).append(name)
        elif name.endswith("_NOT_BUILT"):
            reg.not_built.add(name[: -len("_NOT_BUILT")])
    return reg


def registry_to_doc(reg: Registry) -> dict:
    """Round-trippable through parse_registry: command[0] must be a path
    whose basename is the owning executable; NOT_BUILT has no command;
    direct add_test entries (interpreter command) ride under their bare name
    so no registered name is lost."""
    covered = {n for ns in reg.by_exe.values() for n in ns}
    covered |= {f"{t}_NOT_BUILT" for t in reg.not_built}
    return {"tests": [
        {"name": n, "command": [f"/registry/{exe}"]}
        for exe, ns in reg.by_exe.items() for n in ns
    ] + [{"name": f"{t}_NOT_BUILT", "command": []} for t in sorted(reg.not_built)]
      + [{"name": n, "command": [n]} for n in reg.names if n not in covered]}


def load_registry(build_dir: Path, cache: Path | None) -> Registry:
    if cache is not None and cache.exists():
        try:
            reg = parse_registry(json.loads(cache.read_text()))
            if reg.names:
                return reg
        except (OSError, ValueError):
            pass
        cache.unlink()
    env = dict(os.environ, QT_QPA_PLATFORM=os.environ.get("QT_QPA_PLATFORM", "offscreen"))
    out = subprocess.run(
        ["ctest", "-N", "--show-only=json-v1"], cwd=build_dir, capture_output=True,
        text=True, env=env, timeout=1800,
    )
    if out.returncode != 0:
        raise SystemExit(f"ctest -N failed in {build_dir} (exit {out.returncode}): "
                         f"{out.stderr.strip()[:300]}")
    # ctest prints its JSON on stdout; tolerate leading non-JSON chatter.
    start = out.stdout.find("{")
    try:
        reg = parse_registry(json.loads(out.stdout[start:]))
    except ValueError as exc:
        raise SystemExit(f"ctest -N --show-only=json-v1 produced no JSON: {exc}")
    if not reg.names:
        # An empty registry is an environment failure, never an answer:
        # failing here beats reporting "nothing is pinned" as a pass.
        raise SystemExit(f"ctest -N in {build_dir} listed no tests — build tree populated?")
    if cache is not None:
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_text(json.dumps(registry_to_doc(reg)))
    return reg


def resolve(test_cpp: str, stem_targets: dict[str, set[str]], reg: Registry) -> tuple[list[str], list[str], bool]:
    """(ctest names, NOT_BUILT targets, mapped-at-all) for one pinning test source."""
    stem = Path(test_cpp).stem
    names: list[str] = []
    unbuilt: list[str] = []
    mapped = False
    # The stem is always a candidate target: a source may be its own
    # executable AND be compiled into others (review #7).
    for target in sorted(stem_targets.get(stem, set()) | {stem}):
        owned = list(reg.by_exe.get(target, []))
        # Direct add_test registrations named like the target (non-Catch2);
        # discovered Catch2 names are already in `owned` — never double-count.
        owned += [n for n in reg.names
                  if n not in owned and (n == target or n.startswith(target + "::"))]
        if owned:
            names += owned
            mapped = True
        if target in reg.not_built:
            unbuilt.append(target)
            mapped = True
    return names, unbuilt, mapped


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--diff", metavar="REF",
                    help="also count everything committed since REF (e.g. the merge-base "
                         "with origin/master); default: working-tree changes only")
    ap.add_argument("--root", help="repo root (default: git toplevel of cwd)")
    ap.add_argument("--build-dir", help="build tree for ctest -N (default <root>/.build/linux-dev)")
    ap.add_argument("--registry", help="optional JSON cache of the ctest registry")
    ap.add_argument("--tests", action="store_true",
                    help="print a ctest -R alternation fragment on stdout, report on stderr")
    args = ap.parse_args()

    root = Path(args.root) if args.root else Path(
        git("rev-parse", "--show-toplevel", cwd=Path.cwd()).strip())
    build_dir = Path(args.build_dir) if args.build_dir else root / ".build" / "linux-dev"
    cache = Path(args.registry) if args.registry else None

    pin_map, test_sources = derive_pin_map(root)
    changed = changed_files(root, args.diff)
    impacted = {p: sorted(pin_map[p]) for p in sorted(changed) if p in pin_map}
    if not impacted:
        # --tests mode keeps stdout for the fragment ONLY: the gate merges
        # whatever lands there into its -R regex (review #3).
        print("no changed file is pinned by a test",
              file=sys.stderr if args.tests else sys.stdout)
        return 0

    stem_targets = cmake_target_map(root / "tests", {Path(s).stem for s in test_sources})
    reg = load_registry(build_dir, cache)

    # One source may pin several of the changed files: resolve it ONCE so
    # no name or count is duplicated across PINNED entries.
    resolution: dict[str, tuple[list[str], list[str], bool]] = {}

    def resolved(src: str) -> tuple[list[str], list[str], bool]:
        if src not in resolution:
            resolution[src] = resolve(src, stem_targets, reg)
        return resolution[src]

    report: list[str] = []
    for pinned, sources in impacted.items():
        report.append(f"PINNED {pinned}")
        for src in sources:
            names, unbuilt, mapped = resolved(src)
            if names:
                shown = "; ".join(n[:110] for n in names[:6])
                more = f"; +{len(names) - 6} more" if len(names) > 6 else ""
                report.append(f"  RESOLVED   {src} ({len(names)} test(s)): {shown}{more}")
            for target in unbuilt:
                report.append(f"  NOT_BUILT {src} (target {target})")
            if not mapped:
                report.append(f"  UNMAPPED   {src} (no target or registry entry)")

    all_names: list[str] = []
    unbuilt_targets: set[str] = set()
    unmapped: set[str] = set()
    for src, (names, unbuilt, mapped) in sorted(resolution.items()):
        all_names += names
        unbuilt_targets |= set(unbuilt)
        if not mapped:
            unmapped.add(src)
    fragment = [regex_escape(n) for n in dict.fromkeys(all_names)]
    fragment += [regex_escape(f"{t}_NOT_BUILT") for t in sorted(unbuilt_targets)]
    summary = (f"pin-impact: {len(impacted)} changed pinned file(s); "
               f"{len(fragment)} test(s) selected ({len(all_names)} resolved, "
               f"{len(unbuilt_targets)} not-built placeholder(s)); "
               f"{len(unmapped)} unmapped source(s)")
    if unbuilt_targets:
        summary += ("\n  build the not-built targets, then rerun: cmake --build --preset linux-dev --target "
                    + " ".join(sorted(unbuilt_targets)))

    fragment_text = "|".join(fragment)
    # The gate hands the fragment to `ctest -R` as ONE argument; Linux caps a
    # single argument at MAX_ARG_STRLEN (131072 bytes). A selection beyond the
    # bound is refused with the owning targets named — never an E2BIG that the
    # gate would misreport as "ctest registry unavailable" (review #1).
    too_large = len(fragment_text.encode("utf-8")) > FRAGMENT_MAX_BYTES
    if too_large:
        exe_of = {n: exe for exe, ns in reg.by_exe.items() for n in ns}
        targets = sorted({exe_of[n] for n in all_names if n in exe_of} | unbuilt_targets)
        summary += (f"\n  SELECTION TOO LARGE for one command line "
                    f"({len(fragment_text.encode('utf-8'))} bytes > {FRAGMENT_MAX_BYTES}): "
                    "build and run these targets directly: cmake --build --preset linux-dev --target "
                    + " ".join(targets))

    if args.tests:
        if fragment and not too_large:
            print(fragment_text)
        print("\n".join(report + [summary]), file=sys.stderr)
        if too_large:
            return 4
        if unmapped:
            # A pinning source that cannot be run at all is a gap the gate
            # must not absorb silently (review #4).
            return 3
        return 0
    print("\n".join(report + [summary]))
    return 4 if too_large else 1


if __name__ == "__main__":
    sys.exit(main())
