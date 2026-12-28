#!/usr/bin/env python3
"""Measure which production sources tests/CMakeLists.txt compiles directly.

The debt this script owns: a production ``src/**/*.cpp`` that is compiled into
>= N distinct test targets instead of being built once by a shared test
fixture library.  Every edit-affects-N-binaries cost and every stub-drift risk
of that pattern is proportional to N, so the track that introduced this script
drives the count to zero (or documents each survivor as ``needs-source-seam``).

The parser is a small interpreter for the CMake dialect this file actually
uses — not a general CMake front end:

* ``set`` / ``list(APPEND)`` variable tables (global and per-function scopes);
* ``function`` / ``macro`` definitions replayed at call sites, with
  ``cmake_parse_arguments`` (both the ``${ARGN}`` and the ``PARSE_ARGV n``
  forms) emulated so helper families such as ``sicnu_add_dialog_test``
  attribute their fixed production-source lists to each concrete target;
* ``foreach`` (``IN ITEMS`` / ``IN LISTS`` / plain) with per-iteration
  substitution of the loop variable;
* ``if`` / ``elseif`` / ``else`` blocks are evaluated with union semantics:
  every branch is interpreted.  Branch-exclusive target creation therefore
  stays correct, and unevaluable conditions can only ever over-attribute, in
  the same direction, before and after a change.

Sources are attributed to targets from ``add_executable`` /
``qt_add_executable`` / ``add_library`` / ``target_sources`` argument lists.
``${CMAKE_SOURCE_DIR}/src/...`` and ``../src/...`` both normalize to
``src/...``; only paths under ``src/`` count as production sources.

Modes:
* default — print every production source whose distinct-target count is
  >= ``--min-count`` (default 2), highest first; exit 1 if any hit (alarm),
  0 otherwise (debt clear);
* ``--json`` — dump every production source with its count and targets,
  always exit 0 (measurement, not alarm);
* ``--file SRC`` — print the targets compiling one source.

Registered exemptions (``--allowlist FILE``): a JSON object
``{"entries": [{"source": ..., "reason": ..., "recheck": ...}]}`` naming the
documented ``needs-source-seam`` survivors.  With ``--allowlist``, unregistered
hits still exit 1 (new debt is never exempt just because a registry exists),
and so do *stale* entries whose source no longer has >= min-count targets —
an exemption that stopped matching means the registry no longer describes the
tree and must be pruned before the alarm passes.  An entry may pin its granted
fan-out with ``"max_targets": N``; a registered source compiled by more than N
targets then trips ``FANOUT-EXCEEDED`` (exit 1) — a registry entry never
licenses unbounded growth.  Exit codes: 0 = clean (or ``--json``/``--file``
measurement, which bypass the allowlist), 1 = debt / unregistered / stale /
fan-out, 2 = usage or malformed allowlist (unreadable, duplicate entry, bad
schema).
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_CMAKE_FILE = REPO_ROOT / "tests" / "CMakeLists.txt"

# Production source = repo-relative path under src/ ending in .cpp.
PRODUCTION_RE = re.compile(r"^src/[^`]*\.cpp$")


# --------------------------------------------------------------------------
# Tokenizer / command reader
# --------------------------------------------------------------------------

def strip_comment(line: str) -> str:
    """Drop a trailing # comment, respecting double-quoted strings."""
    in_string = False
    i = 0
    while i < len(line):
        ch = line[i]
        if ch == '"' and (i == 0 or line[i - 1] != "\\"):
            in_string = not in_string
        elif ch == "#" and not in_string:
            return line[:i]
        i += 1
    return line


def read_commands(text: str) -> list[tuple[str, list[str]]]:
    """Parse the file into (command, tokens) pairs.

    A command runs from its name to the parenthesis that balances its
    opening paren.  Tokens are split on whitespace with double-quoted
    strings kept whole (quotes stripped).
    """
    # Join physical lines into logical command strings first: a command ends
    # when its paren depth returns to zero.
    logical: list[str] = []
    buf = ""
    depth = 0
    for raw in text.splitlines():
        line = strip_comment(raw)
        if not buf and not line.strip():
            continue
        buf = (buf + " " + line) if buf else line
        depth += line.count("(") - line.count(")")
        if depth <= 0:
            logical.append(buf.strip())
            buf = ""
            depth = 0
    if buf.strip():
        logical.append(buf.strip())  # unterminated: keep for diagnosis

    commands: list[tuple[str, list[str]]] = []
    for entry in logical:
        m = re.match(r"([A-Za-z_][A-Za-z0-9_]*)\s*\(", entry)
        if not m:
            continue  # stray closing paren of an if(...) expression etc.
        name = m.group(1).lower()
        close = _last_unquoted_paren(entry)
        inner = entry[m.end(): close] if close > m.end() else entry[m.end():]
        commands.append((name, tokenize(inner)))
    return commands


def _last_unquoted_paren(text: str) -> int:
    """Index of the last ')' outside double quotes (rindex is not quote-aware
    and MATCHES regexes with a trailing ')' would truncate the token stream)."""
    in_string = False
    last = -1
    for i, ch in enumerate(text):
        if ch == '"' and (i == 0 or text[i - 1] != "\\"):
            in_string = not in_string
        elif ch == ")" and not in_string:
            last = i
    return last


def tokenize(inner: str) -> list[str]:
    tokens: list[str] = []
    i, n = 0, len(inner)
    while i < n:
        ch = inner[i]
        if ch.isspace():
            i += 1
        elif ch == '"':
            j = i + 1
            while j < n and inner[j] != '"':
                j += 2 if inner[j] == "\\" else 1
            tokens.append(inner[i + 1: j])
            i = j + 1
        else:
            j = i
            while j < n and not inner[j].isspace():
                j += 1
            tokens.append(inner[i:j])
            i = j
    return tokens


# --------------------------------------------------------------------------
# Mini interpreter
# --------------------------------------------------------------------------

class Interp:
    """Walk the command list and record which target compiles which source."""

    def __init__(self) -> None:
        self.globals: dict[str, list[str]] = {}
        self.functions: dict[str, tuple[list[str], list[tuple[str, list[str]]]]] = {}
        # target -> ordered set of resolved repo-relative source paths
        self.target_sources: dict[str, list[str]] = defaultdict(list)
        # target kind ("exe" | "lib") — the debt counts *test executables*
        # only: fixture/support libraries (add_library) are the remedy this
        # track builds, not consumers of the debt.
        self.target_kind: dict[str, str] = {}
        # Every target name defined so far (add_executable/add_library/ALIAS);
        # backs if(TARGET x) evaluation.
        self.targets_seen: set[str] = set()
        # include() cycle guard (resolved paths already processed).
        self._included: set[str] = set()

    # ---- variable expansion -------------------------------------------
    def expand(self, token: str, scope: dict[str, list[str]] | None) -> str:
        """Expand ${VAR} references recursively (bounded), then normalize."""
        seen = 0
        out = token

        def lookup(name: str, scope: dict[str, list[str]] | None) -> str:
            if scope and name in scope:
                return " ".join(scope[name])
            if name in self.globals:
                return " ".join(self.globals[name])
            # Well-known CMake vars this file relies on for path shapes.
            if name == "CMAKE_CURRENT_SOURCE_DIR":
                return "tests"
            if name in ("CMAKE_SOURCE_DIR", "CMAKE_BINARY_DIR", "PROJECT_SOURCE_DIR"):
                return ""
            return ""

        while "${" in out and seen < 16:
            replaced = re.sub(
                r"\$\{([A-Za-z_][A-Za-z0-9_]*)\}",
                lambda m: lookup(m.group(1), scope),
                out,
            )
            if replaced == out:
                break
            out = replaced
            seen += 1
        return out

    @staticmethod
    def normalize(path: str) -> str:
        """Lexically resolve ./ and ../ and strip a leading tests/ hop."""
        if not path:
            return ""
        parts: list[str] = []
        for part in path.replace("\\", "/").split("/"):
            if part in ("", "."):
                continue
            if part == "..":
                if parts and parts[-1] not in ("..", ""):
                    parts.pop()
                continue
            parts.append(part)
        joined = "/".join(parts)
        return joined

    def is_production(self, resolved: str) -> bool:
        return bool(PRODUCTION_RE.match(self.normalize(resolved)))

    # ---- scope entry points -------------------------------------------
    def run_top(self, commands: list[tuple[str, list[str]]]) -> None:
        self._run(commands, {}, 0, len(commands))

    def _run(
        self,
        commands: list[tuple[str, list[str]]],
        scope: dict[str, list[str]],
        start: int,
        end: int,
    ) -> None:
        i = start
        while i < end:
            name, tokens = commands[i]
            if name in ("function", "macro"):
                body, nxt = self._capture_body(commands, i + 1, end)
                if tokens:
                    self.functions[tokens[0].lower()] = (tokens[1:], body)
                i = nxt
                continue
            if name in ("endfunction", "endmacro"):
                i += 1
                continue
            if name == "foreach":
                i = self._run_foreach(commands, i, end, scope)
                continue
            if name == "endforeach":
                i += 1
                continue
            if name == "while":
                # No while() exists in this file today; skip the whole block
                # rather than run a loop body once under loop state.
                i = self._skip_block(commands, i, end, "while", "endwhile")
                continue
            if name in ("endwhile",):
                i += 1
                continue
            if name == "if":
                i = self._run_if(commands, i, end, scope)
                continue
            if name in ("elseif", "else", "endif"):
                # Reached only when a block handler above already consumed
                # its structure; stray ones are skipped.
                i += 1
                continue
            if name == "include":
                i = self._run_include(tokens, scope) or i + 1
                continue
            self._exec(name, tokens, scope)
            i += 1

    @staticmethod
    def _skip_block(
        commands: list[tuple[str, list[str]]],
        start: int,
        end: int,
        open_name: str,
        close_name: str,
    ) -> int:
        depth = 1
        i = start + 1
        while i < end:
            name = commands[i][0]
            if name == open_name:
                depth += 1
            elif name == close_name:
                depth -= 1
                if depth == 0:
                    return i + 1
            i += 1
        return end

    def _run_include(
        self,
        tokens: list[str],
        scope: dict[str, list[str]],
    ) -> None:
        """Process include(<file>) when the expanded path names a real file.

        Module-style includes (include(Catch)) and optional includes of
        absent files are ignored — they only define helpers this dialect
        does not need.  The included commands run in the caller's scope, so
        its set() calls land where later expansions look (audit P0-2: the
        mission-runtime gate sources ride include(SicnuMissionRuntimeSources)).
        """
        if not tokens:
            return None
        path = self.expand(tokens[0], scope)
        if path.startswith("/"):
            # ${CMAKE_SOURCE_DIR} expands to "" here, so "/cmake/x.cmake"
            # is repo-root-relative in practice — try both readings.
            candidates = [Path(path), REPO_ROOT / path.lstrip("/")]
        else:
            candidates = [
                REPO_ROOT / "tests" / path,
                REPO_ROOT / path,
                REPO_ROOT / "cmake" / path,
            ]
        for cand in candidates:
            if cand.is_file():
                resolved = str(cand.resolve())
                if resolved in self._included:
                    return None
                self._included.add(resolved)
                sub = read_commands(cand.read_text(encoding="utf-8"))
                self._run(sub, scope, 0, len(sub))
                return None
        return None

    def _run_if(
        self,
        commands: list[tuple[str, list[str]]],
        start: int,
        end: int,
        scope: dict[str, list[str]],
    ) -> int:
        """Split an if/elseif/else/endif block into branches and run it.

        A branch whose condition evaluates to False is skipped; a branch
        that evaluates to True runs and ends the block; an unevaluable
        condition (None) runs the branch and keeps scanning (union) — the
        same over-attribution direction before and after any change.
        """
        branches: list[tuple[list[str] | None, int, int]] = []
        cur_cond: list[str] | None = commands[start][1]
        cur_start = start + 1
        depth = 1
        j = start + 1
        while j < end:
            n2 = commands[j][0]
            if n2 in ("if", "foreach", "function", "macro"):
                depth += 1
            elif n2 == "endif":
                depth -= 1
                if depth == 0:
                    break
            elif depth == 1 and n2 == "elseif":
                branches.append((cur_cond, cur_start, j))
                cur_cond = commands[j][1]
                cur_start = j + 1
            elif depth == 1 and n2 == "else":
                branches.append((cur_cond, cur_start, j))
                cur_cond = None
                cur_start = j + 1
            j += 1
        branches.append((cur_cond, cur_start, j))
        for cond, bstart, bend in branches:
            if cond is None:
                ev: bool | None = True
            else:
                ev = self._eval_cond(cond, scope)
            if ev is False:
                continue
            self._run(commands, scope, bstart, bend)
            if ev is True:
                break
        return j + 1

    def _deref(self, tok: str, scope: dict[str, list[str]] | None) -> str:
        """Real-CMake operand semantics (audit P0-1): a bare token naming a
        defined variable is dereferenced to its value; quoted literals are
        indistinguishable after tokenization, so a bare token only derefs
        when a variable of that exact name exists (this file always quotes
        string literals, never names variables after test names)."""
        if tok.startswith("$"):
            return self.expand(tok, scope)
        if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", tok):
            bound = None
            if scope and tok in scope:
                bound = scope[tok]
            elif tok in self.globals:
                bound = self.globals[tok]
            if bound:
                return " ".join(bound)
        return tok

    def _eval_cond(
        self,
        tokens: list[str],
        scope: dict[str, list[str]],
    ) -> bool | None:
        """Evaluate the simple condition forms this file uses.

        Returns None (unevaluable → union semantics) for anything with
        boolean connectors, parentheses, or unknown operators.
        """
        toks = tokens
        if any(t in ("AND", "OR") or t in ("(", ")") for t in toks):
            return None
        negate = False
        if toks and toks[0] == "NOT":
            negate = True
            toks = toks[1:]
        if not toks:
            return None
        head = toks[0]
        ev: bool | None
        if head == "EXISTS" and len(toks) >= 2:
            path = self.normalize(self.expand(toks[1], scope))
            ev = (REPO_ROOT / path).exists() if path else False
        elif head == "IS_DIRECTORY" and len(toks) >= 2:
            path = self.normalize(self.expand(toks[1], scope))
            ev = (REPO_ROOT / path).is_dir() if path else False
        elif head == "DEFINED" and len(toks) >= 2:
            name = toks[1]
            ev = name in scope or name in self.globals
        elif head == "TARGET" and len(toks) >= 2:
            name = self.expand(toks[1], scope)
            ev = name in self.targets_seen or None
        elif len(toks) >= 3 and toks[1] == "STREQUAL":
            ev = self._deref(toks[0], scope) == self._deref(toks[2], scope)
        elif len(toks) >= 3 and toks[1] == "MATCHES":
            try:
                ev = re.search(self.expand(toks[2], scope),
                               self._deref(toks[0], scope)) is not None
            except re.error:
                ev = None
        elif len(toks) == 1:
            expanded = self._deref(toks[0], scope).strip()
            if not expanded:
                ev = False  # undefined/empty variable is false in CMake
            elif expanded.lower() in ("true", "on", "yes", "1"):
                ev = True
            elif expanded.lower() in ("false", "off", "no", "0", "ignore",
                                      "notfound", ""):
                ev = False
            else:
                ev = None  # variable holding a name/condition — unknowable
        else:
            ev = None
        if ev is None:
            return None
        return (not ev) if negate else ev

    def _capture_body(
        self,
        commands: list[tuple[str, list[str]]],
        start: int,
        end: int,
    ) -> tuple[list[tuple[str, list[str]]], int]:
        depth = 1
        i = start
        body_start = start
        while i < end:
            name = commands[i][0]
            if name in ("function", "macro"):
                depth += 1
            elif name in ("endfunction", "endmacro"):
                depth -= 1
                if depth == 0:
                    return commands[body_start:i], i + 1
            i += 1
        return commands[body_start:end], end

    def _run_foreach(
        self,
        commands: list[tuple[str, list[str]]],
        start: int,
        end: int,
        scope: dict[str, list[str]],
    ) -> int:
        tokens = commands[start][1]
        if not tokens:
            return start + 1
        var = tokens[0]
        rest = tokens[1:]
        # Expand item tokens up front: `${VAR}` items must not stay literal
        # (audit P3-10), and both space- and semicolon-separated values occur.
        def _items(toks: list[str]) -> list[str]:
            out: list[str] = []
            for tok in toks:
                out.extend(p for p in re.split(r"[; \t]+", self.expand(tok, scope)) if p)
            return out
        if rest and rest[0] == "IN":
            rest = rest[1:]
            if rest and rest[0] == "ITEMS":
                items = _items(rest[1:])
            elif rest and rest[0] == "LISTS":
                items = _items(rest[1:])
            else:
                items = _items(rest)
        else:
            items = _items(rest)
        # Find the matching endforeach (nesting-aware).
        depth = 1
        i = start + 1
        body_start = start + 1
        while i < end:
            name = commands[i][0]
            if name == "foreach":
                depth += 1
            elif name == "endforeach":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        body_end = i
        for item in items:
            inner = dict(scope)
            inner[var] = [item]
            self._run(commands, inner, body_start, body_end)
        return body_end + 1

    # ---- single command -------------------------------------------------
    def _exec(self, name: str, tokens: list[str], scope: dict[str, list[str]]) -> None:
        if name == "set":
            if len(tokens) >= 2 and not any(
                kw in tokens[2:] for kw in ("CACHE", "PARENT_SCOPE", "FORCE")
            ):
                scope[tokens[0]] = tokens[1:]
            elif len(tokens) >= 2 and "CACHE" in tokens[2:]:
                self.globals[tokens[0]] = tokens[1: tokens.index("CACHE")]
            return
        if name == "list" and tokens:
            var = tokens[1]
            op = tokens[0]
            if op == "APPEND":
                scope.setdefault(var, [])
                scope[var] = scope.get(var, []) + tokens[2:]
            elif op == "REMOVE_ITEM" and var in scope:
                drop = set(tokens[2:])
                scope[var] = [t for t in scope[var] if t not in drop]
            return
        if name == "get_filename_component" and len(tokens) >= 2:
            # Only ABSOLUTE/REALPATH modes appear here; keep the path as-is —
            # _attribute relativizes repo-root-prefixed absolute paths.
            scope[tokens[0]] = [self.expand(tokens[1], scope)]
            return
        if name == "cmake_parse_arguments":
            self._parse_arguments(tokens, scope)
            return
        if name in ("add_executable", "qt_add_executable", "add_library",
                    "target_sources") and tokens:
            target = self.expand(tokens[0], scope)
            if name != "target_sources":
                self.targets_seen.add(target)
                self.target_kind[target] = ("lib" if name == "add_library"
                                            else "exe")
                if "ALIAS" in tokens[1:]:
                    alias_idx = tokens.index("ALIAS")
                    if alias_idx + 1 < len(tokens):
                        self.targets_seen.add(self.expand(tokens[alias_idx + 1], scope))
            self._attribute(target, tokens[1:], scope)
            return
        if name in self.functions:
            params, body = self.functions[name]
            inner: dict[str, list[str]] = dict(scope)
            for idx, param in enumerate(params):
                if idx < len(tokens):
                    inner[param] = [tokens[idx]]
            inner["ARGC"] = [str(len(tokens))]
            inner["ARGV"] = list(tokens)
            inner["ARGN"] = list(tokens[len(params):])
            self._run(body, inner, 0, len(body))
            return

    def _parse_arguments(self, tokens: list[str], scope: dict[str, list[str]]) -> None:
        # Forms: cmake_parse_arguments(PREFIX OPTS ONE MULTI ${ARGN}) and
        # cmake_parse_arguments(PARSE_ARGV <n> PREFIX OPTS ONE MULTI ARGS...).
        if not tokens:
            return
        argv: list[str] = []
        argn = scope.get("ARGN", [])
        argv_all = scope.get("ARGV", [])
        if tokens and tokens[0] == "PARSE_ARGV":
            # PARSE_ARGV <n> slices the invocation's ARGV from index <n>
            # (index 0 included — audit P3-11; a truthiness test dropped it).
            argv_index = int(tokens[1]) if len(tokens) > 1 and tokens[1].isdigit() else 0
            argv = argv_all[argv_index:]
            tokens = tokens[2:]
        else:
            argv = list(argn)
        # Prefix is computed AFTER the PARSE_ARGV strip (it is the keyword
        # right behind PARSE_ARGV <n>, e.g. ARG).
        prefix = tokens[0]

        def bind(key: str, values: list[str]) -> None:
            scope[f"{prefix}_{key}"] = values
            if key == "UNPARSED_ARGUMENTS":
                scope[f"{prefix}_UNPARSED"] = values

        options = tokens[1] if len(tokens) > 1 else ""
        one_value = (tokens[2].split(";") if len(tokens) > 2 else [])
        multi_value = (tokens[3].split(";") if len(tokens) > 3 else [])
        keywords = {options, *one_value, *multi_value} - {""}

        seen_keywords: set[str] = set()
        unparsed: list[str] = []
        current_key: str | None = None
        buckets: dict[str, list[str]] = defaultdict(list)
        for tok in argv:
            if tok in keywords:
                current_key = tok
                seen_keywords.add(tok)
            elif current_key:
                buckets[current_key].append(tok)
            else:
                unparsed.append(tok)
        bind("UNPARSED_ARGUMENTS", unparsed)
        # Options bind TRUE when seen (real cmake_parse_arguments semantics;
        # audit P2-8).
        if options:
            for key in options.split(";"):
                if key:
                    bind(key, ["TRUE"] if key in seen_keywords else [])
        for key in one_value:
            if key:
                bind(key, buckets.get(key, []))
        for key in multi_value:
            if key:
                bind(key, buckets.get(key, []))

    def _attribute(self, target: str, tokens: list[str], scope: dict[str, list[str]]) -> None:
        for tok in tokens:
            if tok in ("PRIVATE", "PUBLIC", "INTERFACE", "STATIC", "SHARED",
                       "MODULE", "OBJECT", "UNKNOWN", "IMPORTED", "GLOBAL",
                       "ALIAS", "WIN32", "MACOSX_BUNDLE", "EXCLUDE_FROM_ALL"):
                continue
            # Generator expressions ($<...>) never denote sources; plain
            # ${VAR} references must pass through to expand() below.
            if tok.startswith("$<"):
                continue
            resolved = self.expand(tok, scope)
            for piece in resolved.split():
                if piece.endswith(".cpp") and self.is_production(piece):
                    norm = self.normalize(piece)
                    # Sources reaching the parser through variables like
                    # ${SICNU_MISSION_SRC_ROOT}/src/... arrive absolute;
                    # relativize to the repo root so the production filter
                    # and reporting keys stay repo-relative (audit P0-2).
                    root_prefix = str(REPO_ROOT).rstrip("/") + "/"
                    if norm.startswith(root_prefix):
                        norm = norm[len(root_prefix):]
                    if norm not in self.target_sources[target]:
                        self.target_sources[target].append(norm)


# --------------------------------------------------------------------------
# Reporting
# --------------------------------------------------------------------------

def compute_counts(interp: Interp) -> dict[str, list[str]]:
    by_source: dict[str, set[str]] = defaultdict(set)
    for target, sources in interp.target_sources.items():
        # Only test executables are debt consumers; add_library targets are
        # the shared fixture/support libraries this track consolidates into.
        if interp.target_kind.get(target) != "exe":
            continue
        for src in sources:
            by_source[src].add(target)
    return {src: sorted(tgts) for src, tgts in by_source.items()}


def load_allowlist(path: Path) -> dict[str, dict[str, str]] | None:
    """Parse a registered-exemption file; None (after a message) = fatal."""
    if not path.exists():
        print(f"error: allowlist {path} not found", file=sys.stderr)
        return None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        print(f"error: allowlist {path} is not readable JSON: {exc}", file=sys.stderr)
        return None
    entries = data.get("entries") if isinstance(data, dict) else None
    if not isinstance(entries, list):
        print(f"error: allowlist {path} must be an object with an \"entries\" list",
              file=sys.stderr)
        return None
    out: dict[str, dict[str, str]] = {}
    for i, entry in enumerate(entries):
        if not isinstance(entry, dict):
            print(f"error: allowlist {path} entry #{i} is not an object", file=sys.stderr)
            return None
        fields = {key: entry.get(key, "") for key in ("source", "reason", "recheck")}
        if any(not isinstance(v, str) or not v.strip() for v in fields.values()):
            print(f"error: allowlist {path} entry #{i} needs non-empty "
                  f"source/reason/recheck strings", file=sys.stderr)
            return None
        if fields["source"] in out:
            print(f"error: allowlist {path} lists {fields['source']} twice", file=sys.stderr)
            return None
        # optional fan-out ceiling: pins the exemption to the target count it
        # was granted for, so a registered source that accrues NEW compiling
        # targets still trips the alarm
        max_targets = entry.get("max_targets")
        if max_targets is not None and (
                isinstance(max_targets, bool) or not isinstance(max_targets, int)
                or max_targets < 0):
            print(f"error: allowlist {path} entry #{i} ({fields['source']}): "
                  f"max_targets must be a non-negative integer", file=sys.stderr)
            return None
        fields["max_targets"] = "" if max_targets is None else str(max_targets)
        out[fields["source"]] = fields
    return out


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cmake-file", type=Path, default=DEFAULT_CMAKE_FILE,
                        help="tests CMakeLists to parse (default: %(default)s)")
    parser.add_argument("--min-count", type=int, default=2,
                        help="debt threshold: distinct targets compiling one production source")
    parser.add_argument("--json", action="store_true",
                        help="dump all production sources as JSON; always exit 0")
    parser.add_argument("--top", type=int, default=0,
                        help="limit the printed list to the first N entries")
    parser.add_argument("--file", metavar="SRC",
                        help="print only the targets compiling this source")
    parser.add_argument("--allowlist", metavar="FILE", type=Path,
                        help="JSON of registered exemptions "
                             "({\"entries\": [{\"source\", \"reason\", \"recheck\", "
                             "optional \"max_targets\"}]}); unregistered hits, stale entries and "
                             "fan-out beyond max_targets exit 1; a malformed allowlist exits 2")
    args = parser.parse_args(argv)

    if not args.cmake_file.exists():
        print(f"error: {args.cmake_file} not found", file=sys.stderr)
        return 2

    interp = Interp()
    interp.run_top(read_commands(args.cmake_file.read_text(encoding="utf-8")))
    counts = compute_counts(interp)

    if args.file:
        targets = counts.get(args.file)
        if not targets:
            print(f"{args.file}: not compiled by any parsed target")
            return 0
        print(f"{args.file}: {len(targets)} target(s)")
        for t in targets:
            print(f"  {t}")
        return 0

    debt = sorted(counts.items(), key=lambda kv: (-len(kv[1]), kv[0]))
    hits = [(src, tgts) for src, tgts in debt if len(tgts) >= args.min_count]

    if args.json:
        print(json.dumps({
            "cmake_file": str(args.cmake_file),
            "min_count": args.min_count,
            "production_sources": len(counts),
            "sources_compiled_by_two_or_more": len(hits),
            "entries": [
                {"source": src, "count": len(tgts), "targets": tgts}
                for src, tgts in debt
            ],
        }, indent=2))
        return 0

    total_refs = sum(len(tgts) for _, tgts in debt)
    print(f"production sources compiled directly by test targets: {len(debt)} "
          f"({total_refs} target compilations)")
    print(f"sources compiled by >= {args.min_count} targets: {len(hits)}")

    unregistered: list[tuple[str, list[str]]] = []
    stale: list[str] = []
    fanout: list[tuple[str, int, int]] = []
    if args.allowlist:
        allow = load_allowlist(args.allowlist)
        if allow is None:
            return 2
        registered = set(allow)
        unregistered = [(src, tgts) for src, tgts in hits if src not in registered]
        stale = sorted(registered - {src for src, _ in hits})
        for src, tgts in hits:
            cap = allow[src]["max_targets"]
            if cap and len(tgts) > int(cap):
                fanout.append((src, len(tgts), int(cap)))

    if args.top:
        hits = hits[: args.top]
    for src, tgts in hits:
        print(f"{len(tgts):4d}  {src}")
        if args.top:
            shown = ", ".join(tgts[:6])
            more = f" … (+{len(tgts) - 6} more)" if len(tgts) > 6 else ""
            print(f"      {shown}{more}")
    for src, _ in unregistered:
        print(f"UNREGISTERED  {src}  (exemptions live in {args.allowlist})")
    for src in stale:
        print(f"STALE-ALLOWLIST-ENTRY  {src}  (no longer >= {args.min_count} targets; "
              f"prune {args.allowlist})")
    for src, n, cap in fanout:
        print(f"FANOUT-EXCEEDED  {src}  ({n} targets compile it, allowlist caps at {cap})")
    if args.allowlist:
        return 1 if (unregistered or stale or fanout) else 0
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main())
