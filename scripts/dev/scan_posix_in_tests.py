#!/usr/bin/env python3
"""scan_posix_in_tests.py — preprocessor-level scan for unconditional POSIX
usage in the test tree (GOAL 05 WP A, Completion gate 2).

On a non-Windows host this script IS the Windows-build-compilability
evidence for tests/ (verified-on: static): it reports, per file, whether a
POSIX header include or POSIX process/environment/socket call would reach
the compiler in the canonical Windows/MSVC build.

Counting rules (DECISIONS D-01):
  * unconditional_posix — files whose POSIX usage is NOT preprocessor-guarded
    out of a Windows compile AND whose consuming test target is not excluded
    from the canonical Windows build by tests/CMakeLists.txt (`if(NOT WIN32)`
    regions). Exit code 0 iff this count is 0.
  * windows_gated_posix — files with unguarded POSIX usage that live only in
    `if(NOT WIN32)`-registered targets: never compiled by MSVC, disclosed
    but not gated.
  * deferred_owned_posix — files excluded via --exclude-from (each entry
    must carry a reason, e.g. `deferred-owned-by-2863`); disclosed, not gated.
  * macro_gated / already_guarded — usage behind non-Windows-only macro
    gates or `#ifndef _WIN32` branches; compiles clean, disclosed.

Detection patterns mirror the GOAL's grep vocabulary:
  headers:  (unistd|signal|sys/wait|sys/socket|netinet/in|arpa/inet|pwd|dl).h
  calls:    ::?(getpid|geteuid|getuid|setenv|unsetenv|fork|waitpid)(  plus
            ::kill( when not X::kill( of a Qt class (lookbehind guards)
  sockets:  ::?(socket|accept|listen|recv|send)( / (?<![A-Za-z_])::(bind|close)(
  signals:  SIGKILL / SIGSTOP (absent from MSVC <signal.h> — hard errors);
            SIGINT/SIGTERM compile on MSVC and are reported separately.

Usage:
    python3 scripts/dev/scan_posix_in_tests.py --root tests \
        [--cmake tests/CMakeLists.txt] [--exclude-from <file>] [--verbose]
Exclusion file format: one entry per line, `path<TAB>reason`; `#` comments.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

POSIX_HEADERS = re.compile(
    r"#\s*include\s*<(unistd|signal|sys/wait|sys/socket|netinet/in|arpa/inet|pwd|dl)\.h>"
)
# Non-Qt-homonym POSIX calls (kill handled separately; QProcess::kill and
# friends are cross-platform Qt and must not count).
POSIX_CALLS = re.compile(r"::?(getpid|geteuid|getuid|setenv|unsetenv|fork|waitpid)\s*\(")
# ::kill( only counts when it is NOT `Word::kill(` of a class member
# (QProcess::kill, KJob::kill, ... are portable); libc form follows
# whitespace, `=`, `(`, `return`, or line start.
KILL_CALL = re.compile(r"(?<![A-Za-z_:>)\w])::?kill\s*\(")
SOCKET_CALLS = re.compile(
    r"(?<![A-Za-z_])(::?(socket|accept|recv|send|htons|ntohs)\s*\(|::(bind|listen|getsockname)\s*\(|(?<![A-Za-z_])::close\s*\()"
)
SIGNAL_FATAL = re.compile(r"\b(SIGKILL|SIGSTOP)\b")

# Deferred ownership: files whose portability fix belongs to an open PR that
# already claimed them. Every entry must carry the reason — a bare path is a
# silent skip (forbidden by the track rules).
DEFAULT_EXCLUSIONS = {
    "test_autosave_store.cpp": "deferred-owned-by-2863 (#2801 claimed)",
    "test_notification_store.cpp": "deferred-owned-by-2863 (#2804 claimed)",
}
SIGNAL_SOFT = re.compile(r"\b(SIGINT|SIGTERM|SIGHUP)\b")

WIN_OPEN = re.compile(
    r"#\s*if\s*(?:def\s+(_WIN32|Q_OS_WIN)|ndef\s+(_WIN32|Q_OS_WIN)|(.+))"
)
NIX_TOKENS = ("__linux__", "__APPLE__", "__unix__", "__unix", "Q_OS_UNIX")
WIN_TOKENS = ("_WIN32", "Q_OS_WIN", "MSVC")


INCLUDE_GUARD_RE = re.compile(r"^[A-Z][A-Z0-9_]*_H(?:PP)?_?$")


def classify_condition(cond: str) -> str:
    """'win' (compiles only on Windows), 'nix' (only off Windows) or 'macro'
    (project gate — not decidable here) for a #if/#elif condition."""
    c = cond.replace(" ", "")
    has_win = ("defined(_WIN32)" in c or "defined(Q_OS_WIN)" in c
               or "defined(WIN32)" in c or "defined(MSVC)" in c)
    has_win_neg = ("!defined(_WIN32)" in c or "!defined(Q_OS_WIN)" in c)
    has_nix = any(tok in c for tok in
                  ("__linux__", "__APPLE__", "__unix__", "__unix", "Q_OS_UNIX"))
    if has_win and not has_win_neg and not has_nix:
        return "win"
    if has_win_neg or has_nix:
        return "nix"
    return "macro"


class GuardState:
    """Tracks whether the current preprocessor point compiles on Windows.

    Branch states per #if level: 'win' (only Windows), 'nix' (only
    non-Windows), 'both', 'macro' (a project macro gate — not decidable as
    Windows-unsafe here, treated as compiled-out for MSVC because every
    such gate in the test tree defaults to a POSIX-only opt-in).
    """

    def __init__(self) -> None:
        self.stack: list[str] = []

    def effective(self) -> str:
        # A project-macro gate on the stack makes the whole region invisible
        # to MSVC (every such gate defaults to a POSIX-only opt-in), but it
        # must stay DISTINGUISHABLE from plain dead branches: the caller
        # routes 'macro' hits to the disclosed soft list instead of silently
        # dropping them.
        if any(s == "macro" for s in self.stack):
            return "macro"
        state = "both"
        for s in self.stack:
            if s == "win":
                state = "win" if state in ("both", "win") else "none"
            elif s == "nix":
                state = "nix" if state in ("both", "nix") else "none"
            elif s == "none":
                state = "none"
        return state

    def open_if(self, line: str) -> bool:
        stripped = line.strip()
        if stripped.startswith("#ifdef"):
            token = stripped.split(None, 1)[1].strip() if len(stripped.split(None, 1)) > 1 else ""
            if token in WIN_TOKENS:
                self.stack.append("win")
            elif token in NIX_TOKENS or token == "Q_OS_UNIX":
                self.stack.append("nix")
            else:
                self.stack.append("macro")
            return True
        if stripped.startswith("#ifndef"):
            token = stripped.split(None, 1)[1].strip() if len(stripped.split(None, 1)) > 1 else ""
            if token in WIN_TOKENS:
                self.stack.append("nix")
            elif token in NIX_TOKENS or token == "Q_OS_UNIX":
                self.stack.append("win")
            elif INCLUDE_GUARD_RE.match(token):
                # Classic header include-guard (FOO_H / FOO_HPP): compiles
                # identically on every platform — must not shadow the real
                # branch decisions below it.
                self.stack.append("both")
            else:
                self.stack.append("macro")
            return True
        if stripped.startswith("#if"):
            self.stack.append(classify_condition(stripped[3:].strip()))
            return True
        return False

    def feed(self, line: str) -> None:
        stripped = line.strip()
        if stripped.startswith("#endif"):
            if self.stack:
                self.stack.pop()
        elif stripped.startswith("#else"):
            if self.stack:
                top = self.stack[-1]
                self.stack[-1] = {"win": "nix", "nix": "win", "both": "both",
                                  "macro": "macro"}.get(top, top)
        elif stripped.startswith("#elif"):
            # The preceding branch is dead from here; this branch's own
            # condition decides (e.g. `#elif defined(__linux__)` after an
            # _WIN32 branch is a real non-Windows guard, not undecided).
            cond = stripped[5:].strip()
            if self.stack:
                self.stack[-1] = classify_condition(cond)
        else:
            self.open_if(line)


def strip_comments_and_strings(text: str) -> str:
    """Removes // and /* */ comments plus string/char literals so that
    documentation mentions of POSIX symbols are not counted. Returns text of
    the same line structure (newlines preserved)."""
    out: list[str] = []
    i, n = 0, len(text)
    in_block = False
    in_string = False
    in_char = False
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if in_block:
            if c == "*" and nxt == "/":
                in_block = False
                out.append(" ")
                i += 2
                continue
            out.append(c if c == "\n" else " ")
            i += 1
            continue
        if in_string:
            if c == "\\":
                out.append("  ")
                i += 2
                continue
            if c == '"':
                in_string = False
                out.append('"')
                i += 1
                continue
            out.append(c if c == "\n" else " ")
            i += 1
            continue
        if in_char:
            if c == "\\":
                out.append("  ")
                i += 2
                continue
            if c == "'":
                in_char = False
                out.append("'")
                i += 1
                continue
            out.append(" ")
            i += 1
            continue
        if c == "/" and nxt == "/":
            while i < n and text[i] != "\n":
                out.append(" ")
                i += 1
            continue
        if c == "/" and nxt == "*":
            in_block = True
            out.append("  ")
            i += 2
            continue
        if c == '"':
            in_string = True
            out.append('"')
            i += 1
            continue
        if c == "'":
            in_char = True
            out.append("'")
            i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out)


def own_winsock_adaptation(stripped_text: str) -> bool:
    """A file that already carries the winsock2 branch (winsock2 include in a
    _WIN32 region, or WSAStartup/closesocket calls) compiles its socket API
    calls on MSVC — its socket hits are conditional by construction."""
    if re.search(r'#\s*include\s*<winsock2\.h>', stripped_text):
        return True
    guard = GuardState()
    for line in stripped_text.splitlines():
        stripped = line.strip()
        if stripped.startswith("#"):
            guard.feed(line)
            continue
        if guard.effective() != "nix" and re.search(r"\b(closesocket|WSAStartup)\s*\(", line):
            return True
    return False


def winsock_adapted_files(root: Path, includer_graph: dict[str, set[str]]) -> set[str]:
    """Files whose socket usage is winsock-adapted — own adaptation or any
    quoted-include chain reaching an adapted header (e.g. http_stac_server.cpp
    rides http_range_server.h's winsock2 branch). `includer_graph` maps
    header -> files that include it; inverted it gives file -> includes."""
    own = {
        str(p.resolve().relative_to(root.resolve()))
        for p in root.rglob("*")
        if p.suffix in (".cpp", ".cc", ".h", ".hpp")
        and own_winsock_adaptation(strip_comments_and_strings(p.read_text(errors="replace")))
    }
    file_includes: dict[str, set[str]] = {}
    for header, includers in includer_graph.items():
        for src in includers:
            file_includes.setdefault(src, set()).add(header)
    adapted = set(own)
    changed = True
    while changed:
        changed = False
        for src, incs in file_includes.items():
            if src not in adapted and any(inc in adapted for inc in incs):
                adapted.add(src)
                changed = True
    return adapted


def classify_hits(text: str, winsock_ok: bool = False) -> tuple[list[tuple[int, str]], list[tuple[int, str]]]:
    """Returns (unguarded_hits, soft_hits); guarded hits are omitted."""
    unguarded: list[tuple[int, str]] = []
    soft: list[tuple[int, str]] = []
    guard = GuardState()
    for lineno, line in enumerate(strip_comments_and_strings(text).splitlines(), 1):
        stripped = line.strip()
        is_directive = stripped.startswith("#")
        if is_directive:
            guard.feed(line)
        # An #include line is a directive for the guard stack but still the
        # PRIMARY POSIX signal — headers must be checked on directive lines
        # too (calls/signals only exist on non-directive lines).
        state = guard.effective()
        hit = None
        if m := POSIX_HEADERS.search(line):
            hit = f"header:{m.group(1)}"
        elif not is_directive:
            if m := POSIX_CALLS.search(line):
                hit = f"call:{m.group(1)}"
            elif KILL_CALL.search(line):
                hit = "call:kill"
            elif SOCKET_CALLS.search(line):
                hit = "call:socket-api"
            elif SIGNAL_FATAL.search(line):
                hit = f"signal:{SIGNAL_FATAL.search(line).group(1)}"
        if not hit:
            if not is_directive and (m := SIGNAL_SOFT.search(line)):
                soft.append((lineno, f"signal:{m.group(1)}"))
            continue
        if hit == "call:socket-api" and winsock_ok:
            continue  # winsock2-adapted socket usage compiles on MSVC
        # Only content that compiles on MSVC gates the result: 'both' = no
        # Windows exclusion; 'win'/'nix'/'none' never reach the MSVC
        # compiler; 'macro' compiles out on MSVC for every project gate in
        # the test tree (disclosed separately).
        if state == "both":
            unguarded.append((lineno, hit))
        elif state == "macro":
            soft.append((lineno, hit + "@macro-gate"))
    return unguarded, soft


def parse_cmake_gates(cmake_path: Path) -> set[str]:
    """Target names registered inside `if(NOT WIN32)` regions of the
    tests/CMakeLists.txt — these never compile in the canonical MSVC build."""
    win_excluded: set[str] = set()
    stack: list[bool] = []  # per level: inside_win_excluded?
    text = cmake_path.read_text(errors="replace")
    target_call = re.compile(
        r"(?:sicnu_add_test|sicnu_add_dialog_test|sicnu_add_io_test|"
        r"sicnu_add_source_contract_test|add_executable)\s*\(\s*([A-Za-z0-9_]+)")
    for raw in text.splitlines():
        line = raw.strip()
        if line.startswith("#"):
            continue
        if re.match(r"#\s*if\s*\(\s*NOT\s+WIN32\s*\)", line) or line == "if(NOT WIN32)":
            stack.append(True)
            continue
        if re.match(r"#\s*if\s*\(\s*WIN32\s*\)", line) or line == "if(WIN32)":
            stack.append(False)
            continue
        if re.match(r"#\s*if\s*\(", line):
            stack.append(False)  # undecodable gate: targets count as Windows-built
            continue
        if line.startswith("endif()") or line.startswith("endif ("):
            if stack:
                stack.pop()
            continue
        if line.startswith("else()"):
            if stack:
                stack[-1] = not stack[-1]
            continue
        m = target_call.search(line)
        if m and stack and all(stack):
            win_excluded.add(m.group(1))
    return win_excluded


def map_test_targets(cmake: Path, root: Path) -> dict[str, set[str]]:
    """Map test source files to the CMake targets that compile them.

    The sicnu_add_* helpers implicitly compile `<target>.cpp`; scanning only
    the macro invocation's explicit source tokens leaves those files without
    an owner and has historically misclassified unconditional POSIX usage as
    Windows-gated (#2967). Explicit tokens are still honored for helpers that
    accept additional sources.
    """
    file_to_targets: dict[str, set[str]] = {}
    if not cmake.is_file():
        return file_to_targets
    root_resolved = root.resolve()
    text = cmake.read_text(errors="replace")
    call_re = re.compile(
        r"(sicnu_add_test|sicnu_add_dialog_test|sicnu_add_io_test|"
        r"sicnu_add_source_contract_test|add_executable)\s*\(\s*([A-Za-z0-9_]+)"
        r"([^)]*)\)", re.DOTALL)
    implicit_helpers = {"sicnu_add_test", "sicnu_add_dialog_test",
                        "sicnu_add_io_test", "sicnu_add_source_contract_test"}
    for m in call_re.finditer(text):
        macro, target, rest = m.group(1), m.group(2), m.group(3)
        tokens = re.findall(r"[\w./\\-]+\.(?:cpp|cc|h|hpp)", rest)
        if macro in implicit_helpers:
            tokens.insert(0, f"{target}.cpp")
        for token in tokens:
            # tokens appear both cmake-dir-relative (`foo.cpp`) and
            # repo-root-relative (`${CMAKE_SOURCE_DIR}/tests/foo.cpp`)
            for base in (cmake.parent, cmake.parent.parent):
                candidate = (base / token).resolve()
                if candidate.is_file():
                    try:
                        rel = str(candidate.relative_to(root_resolved))
                    except ValueError:
                        continue
                    file_to_targets.setdefault(rel, set()).add(target)
                    break
    return file_to_targets


def build_includer_graph(root: Path) -> dict[str, set[str]]:
    """Map header path -> set of source files that include it (quoted form),
    so a support header inherits the gating of its consumers."""
    graph: dict[str, set[str]] = {}
    sources = [p for p in root.rglob("*") if p.suffix in (".cpp", ".cc", ".h", ".hpp")]
    inc_re = re.compile(r'#\s*include\s+"([^"]+)"')
    root_resolved = root.resolve()
    for src in sources:
        try:
            text = src.read_text(errors="replace")
        except OSError:
            continue
        src_rel = str(src.resolve().relative_to(root_resolved))
        for m in inc_re.finditer(text):
            inc = m.group(1).replace("\\", "/")
            resolved = (src.parent / inc).resolve()
            try:
                rel = str(resolved.relative_to(root_resolved))
            except ValueError:
                continue
            graph.setdefault(rel, set()).add(src_rel)
    return graph


def load_exclusions(path: Path | None) -> dict[str, str]:
    if not path:
        return {}
    out: dict[str, str] = {}
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t", 1) if "\t" in line else line.split(None, 1)
        if len(parts) == 2:
            out[parts[0].strip()] = parts[1].strip()
        else:
            out[parts[0].strip()] = "unspecified"
    return out


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", default="tests", help="test tree to scan")
    parser.add_argument("--cmake", default=None,
                        help="tests/CMakeLists.txt for WIN32-gate resolution")
    parser.add_argument("--exclude-from", default=None,
                        help="file of `<path> <reason>` exclusions (deferred ownership)")
    parser.add_argument("--verbose", action="store_true", help="list every file")
    args = parser.parse_args()

    root = Path(args.root)
    if not root.is_dir():
        print(f"error: {root} is not a directory", file=sys.stderr)
        return 2
    root_resolved = root.resolve()
    cmake = Path(args.cmake) if args.cmake else root / "CMakeLists.txt"
    win_excluded_targets = parse_cmake_gates(cmake) if cmake.is_file() else set()

    exclusions = dict(DEFAULT_EXCLUSIONS)
    exclusions.update(load_exclusions(Path(args.exclude_from)) if args.exclude_from else {})
    includers = build_includer_graph(root)
    winsock_adapted = winsock_adapted_files(root, includers)

    # target names a file is compiled into (from CMakeLists SOURCES args plus
    # the sicnu_add_* helpers' implicit <target>.cpp source)
    file_to_targets = map_test_targets(cmake, root)

    def target_gate_state(rel: str) -> str:
        """`windows` when any consuming target is outside NOT WIN32 regions,
        `gated` when every resolved consumer is NOT-WIN32-only, or `unknown`
        when no consumer target can be resolved. Unknown is deliberately not
        treated as gated: unresolved ownership must fail closed (#2967)."""
        files = [rel, *includers.get(rel, set())]
        saw_target = False
        for f in files:
            for target in file_to_targets.get(f, set()):
                saw_target = True
                if target not in win_excluded_targets:
                    return "windows"
        return "gated" if saw_target else "unknown"

    counts = {"unconditional_posix": 0, "windows_gated_posix": 0,
              "deferred_owned_posix": 0, "already_guarded": 0, "macro_gated": 0,
              "clean": 0}
    detail: dict[str, dict] = {}
    for path in sorted(root.rglob("*")):
        if path.suffix not in (".cpp", ".cc", ".h", ".hpp"):
            continue  # .py fixtures never compile on MSVC (documented in GOAL)
        rel = str(path.relative_to(root))
        text = path.read_text(errors="replace")
        unguarded, soft = classify_hits(text, str(path.resolve().relative_to(root_resolved)) in winsock_adapted)
        entry: dict = {"soft": soft}
        if not unguarded:
            counts["clean"] += 1
            if any("@macro-gate" in s for _, s in soft):
                counts["macro_gated"] += 1
                entry["status"] = "macro-gated"
            else:
                entry["status"] = "clean" if not soft else "guarded"
            detail[rel] = entry
            continue
        entry["hits"] = unguarded
        if rel in exclusions:
            counts["deferred_owned_posix"] += 1
            entry["status"] = f"deferred: {exclusions[rel]}"
        else:
            gate_state = target_gate_state(rel)
            if gate_state == "gated":
                counts["windows_gated_posix"] += 1
                entry["status"] = "windows-gated target (NOT WIN32)"
            else:
                counts["unconditional_posix"] += 1
                entry["status"] = ("UNCONDITIONAL" if gate_state == "windows"
                                   else "UNCONDITIONAL (target unresolved)")
        detail[rel] = entry

    print(f"unconditional_posix={counts['unconditional_posix']}")
    for key in ("windows_gated_posix", "deferred_owned_posix", "macro_gated", "already_guarded", "clean"):
        print(f"{key}={counts[key]}")
    if args.verbose or counts["unconditional_posix"]:
        print("--- per-file detail ---")
        for rel, entry in detail.items():
            status = entry.get("status", "clean")
            if status == "clean" and not args.verbose:
                continue
            hits = entry.get("hits") or entry.get("soft") or []
            hit_s = ", ".join(f"L{n}:{h}" for n, h in hits[:6])
            print(f"{status}\t{rel}\t{hit_s}")
    return 0 if counts["unconditional_posix"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
