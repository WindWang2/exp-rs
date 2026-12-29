#!/usr/bin/env python3
"""check_translation_freshness.py — .ts freshness gate for #1489's residual.

Regenerates the zh_CN translation catalog with the SAME lupdate invocation
the build uses (the argument list is parsed out of the
`add_custom_target(sicnu_i18n_update ...)` command in the root CMakeLists.txt,
so the gate and the build target cannot drift) into a TEMPORARY file — the
tracked resources/translations/sicnu_zh_CN.ts is never rewritten — and then
compares, per message identity (context, source, comment, id), while
preserving duplicate entries as a multiset:

  FAIL conditions (exit 1)
    - the tracked .ts carries more `type="unfinished"` messages than the
      tolerated baseline (--baseline-tolerance, default 0: a fully translated
      catalog is the steady state this repo is in);
    - the regenerated catalog contains a message identity/multiplicity the
      tracked .ts does not have at all — i.e. a source string was added to
      the scanned directories without refreshing/Translating the .ts.

  WARN conditions (never fatal)
    - tracked entries that the regeneration dropped (stale/obsolete: removed
      sources; `-no-obsolete` deletes them on the next real update);
    - a message that regressed to unfinished in the regen while the tracked
      file holds a finished translation (lupdate preserves translations, so
      this would indicate toolchain oddity worth eyeballing).

`--selftest` constructs positive and negative fixtures in a temp directory
and runs the REAL lupdate + comparison against them.

Exit codes: 0 = fresh, 1 = gate failure, 2 = environment error (no lupdate,
unreadable inputs).
"""

from __future__ import annotations

import argparse
import os
from collections import Counter, defaultdict
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

# Fallback ONLY for --dirs-less invocations outside a repo checkout. In the
# normal path the list is parsed from CMakeLists.txt's sicnu_i18n_update
# target; only the DIRECTORY list is parsed that way — the lupdate flags
# below in run_lupdate() are hardcoded to match that target and must be
# updated together if the target's flags ever change.
DEFAULT_LUPDATE_DIRS = [
    "src/app", "src/gui", "src/core", "src/processing", "src/analysis",
    "src/agent", "src/agent_ops", "src/workflow", "src/experiment_studio",
    "src/teaching_admin", "src/teaching", "src/operators", "src/ui",
    "src/python",
]

LUPDATE_CANDIDATES = [
    "/usr/lib/qt6/bin/lupdate",
    "/usr/lib/qt6/bin/lupdate-qt6",
]


def find_lupdate(explicit: str | None) -> str | None:
    if explicit:
        return explicit if Path(explicit).is_file() else None
    env_lupdate = os.environ.get("LUPDATE")
    if env_lupdate:
        # A dangling $LUPDATE must surface as the documented environment error
        # (exit 2), not escape as an uncaught FileNotFoundError from subprocess
        # (exit 1). A bare name that PATH resolves is not dangling (subprocess
        # resolved it before this check existed), so honour it too.
        return env_lupdate if (Path(env_lupdate).is_file()
                               or shutil.which(env_lupdate)) else None
    for cand in LUPDATE_CANDIDATES:
        if Path(cand).is_file():
            return cand
    return shutil.which("lupdate")


def _cmake_bracket_open(text: str, at: int) -> tuple[str, int] | None:
    """Return (closing delimiter, content start) for a CMake bracket open at `at`."""
    if at >= len(text) or text[at] != "[":
        return None
    end = at + 1
    while end < len(text) and text[end] == "=":
        end += 1
    if end < len(text) and text[end] == "[":
        return "]" + "=" * (end - at - 1) + "]", end + 1
    return None


def _cmake_command_arguments(text: str, open_at: int) -> tuple[list[str], int] | None:
    """Tokenize the CMake invocation whose `(` is at `open_at`.

    Returns (arguments, closing-paren index), or None for unterminated input.
    Quoted and bracket arguments may contain whitespace and `)`; backslash
    escapes the next character and comments behave as whitespace. Unescaped
    parentheses are not valid in unquoted CMake arguments, so the first
    unquoted `)` is the invocation end.
    """
    tokens: list[str] = []
    buf: list[str] = []
    in_token = False
    quoted = False
    escaped = False
    line_comment = False
    i = open_at + 1

    def finish() -> None:
        nonlocal in_token
        if in_token:
            tokens.append("".join(buf))
            buf.clear()
            in_token = False

    while i < len(text):
        ch = text[i]
        if line_comment:
            if ch == "\n":
                line_comment = False
            i += 1
            continue
        if escaped:
            escapes = {"n": "\n", "r": "\r", "t": "\t"}
            buf.append(escapes.get(ch, ch))
            escaped = False
            in_token = True
            i += 1
            continue
        if quoted:
            if ch == "\\":
                escaped = True
            elif ch == '"':
                quoted = False
            else:
                buf.append(ch)
            in_token = True
            i += 1
            continue
        if ch == "#":
            finish()
            bracket = _cmake_bracket_open(text, i + 1)
            if bracket is not None:
                closer, content_start = bracket
                close_at = text.find(closer, content_start)
                if close_at < 0:
                    return None
                i = close_at + len(closer)
            else:
                line_comment = True
                i += 1
            continue
        if ch == "[":
            bracket = _cmake_bracket_open(text, i)
            if bracket is not None:
                closer, content_start = bracket
                close_at = text.find(closer, content_start)
                if close_at < 0:
                    return None
                buf.append(text[content_start:close_at])
                in_token = True
                i = close_at + len(closer)
                continue
        if ch == "\\":
            escaped = True
            in_token = True
            i += 1
            continue
        if ch == '"':
            quoted = True
            in_token = True
            i += 1
            continue
        if ch.isspace():
            finish()
            i += 1
            continue
        if ch == ")":
            finish()
            return tokens, i
        buf.append(ch)
        in_token = True
        i += 1
    return None


def lupdate_dirs_from_cmake(repo_root: Path) -> list[str] | None:
    """Extract the source-dir list from the sicnu_i18n_update target.

    The COMMAND line looks like:
      COMMAND Qt6::lupdate -no-obsolete -locations none src/app src/gui ...
              -ts resources/translations/sicnu_zh_CN.ts
    Tokens before `-ts` that are not flag-like are the scanned directories.
    The invocation is scanned with CMake quoting/comment rules: a `)` inside a
    quoted argument must not truncate the token stream.
    """
    cmake = repo_root / "CMakeLists.txt"
    try:
        text = cmake.read_text(encoding="utf-8")
    except OSError:
        return None

    target_tokens: list[str] | None = None
    for match in re.finditer(r"\badd_custom_target\s*\(", text, re.IGNORECASE):
        parsed = _cmake_command_arguments(text, match.end() - 1)
        if parsed is None:
            continue
        tokens = parsed[0]
        if tokens and tokens[0] == "sicnu_i18n_update":
            target_tokens = tokens
            break
    if target_tokens is None:
        return None

    scope: list[str] | None = None
    for command_at, tok in enumerate(target_tokens):
        if tok != "COMMAND":
            continue
        try:
            ts_at = target_tokens.index("-ts", command_at + 1)
        except ValueError:
            continue
        command = target_tokens[command_at + 1:ts_at]
        if command and "lupdate" in command[0]:
            scope = command[1:]
            break
    if scope is None:
        return None

    inputs = []
    # lupdate flags that CONSUME a following value token (which must not be
    # mistaken for a scanned input, e.g. "-locations none" or "-I include").
    valued_flags = {
        "-I", "-locations", "-extensions", "-disable-heuristic", "-project",
        "-pro", "-pro-out", "-source-language", "-target-language",
        "-tr-function-alias", "-encoding", "-codecfortr", "-codecforsource",
        "-markuntranslated", "-stripprefix",
    }
    expect_value = False
    for tok in scope:
        if expect_value:
            expect_value = False
            continue
        if tok in valued_flags:
            expect_value = True
            continue
        if tok.startswith("-"):
            continue
        inputs.append(tok)
    return inputs or None


def parse_ts(path: Path) -> list[dict]:
    """Return one entry per <message>, never collapsing duplicates.

    Qt uses <comment> to disambiguate repeated source text in the same context
    (and id-based catalogs carry a message id). A plain (context, source) dict
    overwrite loses every duplicate but the last, so both unfinished counts and
    new-message detection must operate on the full multiset of entries.
    """
    root = ET.parse(path).getroot()
    entries: list[dict] = []
    for context in root.findall("context"):
        name = (context.findtext("name") or "").strip()
        for message in context.findall("message"):
            source = message.findtext("source")
            if source is None:
                continue
            translation = message.find("translation")
            comment = (message.findtext("comment") or "")
            message_id = message.get("id") or ""
            key = (name, source, comment, message_id)
            entries.append({
                "key": key,
                "context": name,
                "source": source,
                "comment": comment,
                "id": message_id,
                "text": (translation.text or "") if translation is not None else "",
                "unfinished": translation is not None
                and translation.get("type") == "unfinished",
                "vanished": translation is not None
                and translation.get("type") == "vanished",
            })
    return entries


def _key_counts(entries: list[dict]) -> Counter:
    return Counter(entry["key"] for entry in entries)


def _multiset_items(counts: Counter) -> list[tuple[str, str, str, str]]:
    """Expand a multiset difference into one key per unmatched occurrence."""
    out: list[tuple[str, str, str, str]] = []
    for key, count in sorted(counts.items()):
        out.extend([key] * count)
    return out


def _format_key(key: tuple[str, str, str, str]) -> str:
    context, source, comment, message_id = key
    rendered = f"context='{context}' source='{source[:80]}'"
    if comment:
        rendered += f" comment='{comment[:60]}'"
    if message_id:
        rendered += f" id='{message_id}'"
    return rendered


def run_lupdate(lupdate: str, dirs: list[str], ts_out: Path, cwd: Path,
                extra_args: list[str] | None = None) -> None:
    # "-locations none" must reach lupdate as two argv entries — CMake splits
    # the COMMAND line the same way (the invocation this gate mirrors).
    cmd = [lupdate, "-no-obsolete", "-locations", "none", *(extra_args or []),
           *dirs, "-ts", str(ts_out)]
    # errors="replace": lupdate's stderr can carry locale-encoded bytes (e.g.
    # file paths under a non-UTF-8 locale); a decode error here would exit 1
    # looking like a gate failure (review R2 observation).
    proc = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True,
                          errors="replace", timeout=900)
    # lupdate exits 0 even with extraction warnings; a missing output file is
    # the real failure signal. A non-zero exit is one too: callers pre-seed
    # ts_out with the tracked catalog ("lupdate merges into an existing .ts"),
    # so a failed run (unknown flag such as a Qt5 lupdate without
    # `-locations none`, a broken $LUPDATE wrapper, loader exit 127) would
    # otherwise be compared against that copy and report a false PASS (#2179).
    if proc.returncode != 0 or not ts_out.is_file():
        raise RuntimeError(
            f"lupdate failed (exit {proc.returncode}, output written: "
            f"{ts_out.is_file()}):\n"
            + (proc.stderr or "")[-2000:]
        )


def compare(tracked: list[dict], regen: list[dict], tolerance: int):
    failures: list[str] = []
    warnings: list[str] = []

    unfinished = sorted((entry for entry in tracked if entry["unfinished"]),
                        key=lambda entry: entry["key"])
    if len(unfinished) > tolerance:
        for entry in unfinished[:20]:
            failures.append(
                f"unfinished in tracked .ts (baseline tolerance {tolerance}): "
                f"{_format_key(entry['key'])}"
            )
        if len(unfinished) > 20:
            failures.append(f"... and {len(unfinished) - 20} more unfinished entries")

    tracked_counts = _key_counts(tracked)
    regen_counts = _key_counts(regen)
    # Multiset difference: adding a second/third occurrence of an already
    # known (context, source, comment, id) is still a new untranslated message.
    new_messages = _multiset_items(regen_counts - tracked_counts)
    for key in new_messages[:20]:
        failures.append(
            f"new untranslated message (missing from tracked .ts): "
            f"{_format_key(key)}"
        )
    if len(new_messages) > 20:
        failures.append(f"... and {len(new_messages) - 20} more new messages")

    tracked_by_key = defaultdict(list)
    regen_by_key = defaultdict(list)
    for entry in tracked:
        tracked_by_key[entry["key"]].append(entry)
    for entry in regen:
        regen_by_key[entry["key"]].append(entry)
    regressed = []
    for key in sorted(set(tracked_by_key) & set(regen_by_key)):
        if (any(entry["unfinished"] for entry in regen_by_key[key])
                and any(not entry["unfinished"] for entry in tracked_by_key[key])):
            regressed.append(key)
    for key in regressed[:5]:
        warnings.append(
            f"regen marks unfinished but tracked has a translation "
            f"(toolchain oddity): {_format_key(key)}"
        )

    # Stale detection uses the same multiset discipline in the opposite
    # direction; otherwise removing only one duplicate would be invisible.
    stale = _multiset_items(tracked_counts - regen_counts)
    if stale:
        warnings.append(
            f"{len(stale)} tracked entries not present in regeneration "
            f"(stale sources; -no-obsolete will drop them on the next update). "
            f"First few: " + "; ".join(_format_key(key) for key in stale[:5])
        )
    return failures, warnings


def gate(repo_root: Path, lupdate: str, ts_path: Path, dirs: list[str],
         tolerance: int) -> int:
    with tempfile.TemporaryDirectory(prefix="t09-ts-freshness-") as tmp:
        regen = Path(tmp) / "regen.ts"
        shutil.copyfile(ts_path, regen)  # lupdate merges into an existing .ts
        # Remember the pre-seeded copy: a successful lupdate must rewrite it.
        # Without this proof, a wrapper that exits 0 without writing anything
        # leaves the tracked copy in place and the comparison below silently
        # reports zero differences (#2179).
        seeded = regen.stat()
        try:
            run_lupdate(lupdate, dirs, regen, repo_root)
            written = regen.stat()
            if ((written.st_mtime_ns, written.st_size)
                    == (seeded.st_mtime_ns, seeded.st_size)):
                raise RuntimeError(
                    "lupdate reported success but did not rewrite the output "
                    f"file ({regen})")
        except (RuntimeError, subprocess.TimeoutExpired) as exc:
            print(f"ERROR: lupdate run failed: {exc}", file=sys.stderr)
            return 2
        tracked = parse_ts(ts_path)
        fresh = parse_ts(regen)

    print(f"tracked .ts : {len(tracked)} messages")
    print(f"regenerated : {len(fresh)} messages (dirs: {' '.join(dirs)})")
    failures, warnings = compare(tracked, fresh, tolerance)
    for w in warnings:
        print("WARN:", w)
    if failures:
        for f in failures:
            print("FAIL:", f)
        print(f"FRESHNESS GATE: FAIL ({len(failures)} problem(s))")
        return 1
    print("FRESHNESS GATE: PASS "
          f"(unfinished={sum(1 for entry in tracked if entry['unfinished'])}<= {tolerance}, "
          f"new messages=0)")
    return 0


def selftest(lupdate: str) -> int:
    """Constructive pos/neg cases with a REAL lupdate run on a tiny fixture."""
    widget = (
        "#include <QWidget>\n"
        "class FakeWidget : public QWidget\n"
        "{\n"
        "    Q_OBJECT\n"
        "public:\n"
        "    void farewells();\n"
        "};\n"
        "void FakeWidget::farewells()\n"
        "{\n"
        "    tr(\"Hello\");\n"
        "    tr(\"Bye\");\n"
        "}\n"
    )
    ok = True
    with tempfile.TemporaryDirectory(prefix="t09-selftest-") as tmp:
        root = Path(tmp)
        src = root / "src" / "fake"
        src.mkdir(parents=True)
        (src / "widget.cpp").write_text(widget, encoding="utf-8")

        try:
            base = root / "base.ts"
            # -target-language: a .ts without a language attribute is never
            # updated by lupdate ("does not specify any target languages"),
            # so the fixture root must be created with one declared.
            run_lupdate(lupdate, ["src/fake"], base, root,
                        extra_args=["-source-language", "en", "-target-language", "zh_CN"])
        except (RuntimeError, subprocess.TimeoutExpired) as exc:
            print(f"SELFTEST: FAIL (lupdate could not process the fixture: {exc})")
            return 1
        # fill both messages with translations
        tree = ET.parse(base)
        for message in tree.getroot().iter("message"):
            tr = message.find("translation")
            if tr is not None:
                tr.attrib.pop("type", None)
                tr.text = "已翻译"
        complete = root / "complete.ts"
        tree.write(complete, encoding="utf-8", xml_declaration=True)

        # positive: tracked == regenerated-with-translations -> PASS
        regen = root / "pos_regen.ts"
        shutil.copyfile(complete, regen)
        run_lupdate(lupdate, ["src/fake"], regen, root)
        failures, _ = compare(parse_ts(complete), parse_ts(regen), 0)
        print("selftest positive (complete catalog):",
              "PASS" if not failures else f"FAIL {failures}")
        ok = ok and not failures

        # negative 1: a new source string the tracked .ts lacks
        (src / "widget.cpp").write_text(widget.replace(
            '    tr("Bye");\n', '    tr("Bye");\n    tr("New String");\n'), encoding="utf-8")
        regen2 = root / "neg_regen.ts"
        shutil.copyfile(complete, regen2)
        run_lupdate(lupdate, ["src/fake"], regen2, root)
        failures2, _ = compare(parse_ts(complete), parse_ts(regen2), 0)
        detected = any("new untranslated" in f for f in failures2)
        print("selftest negative (new message undetected=BAD):",
              "PASS (detected)" if detected else "FAIL (missed)")
        ok = ok and detected

        # negative 2: unfinished in the tracked file above tolerance
        tree2 = ET.parse(complete)
        for message in tree2.getroot().iter("message"):
            source = message.findtext("source")
            if source == "Hello":
                tr = message.find("translation")
                tr.set("type", "unfinished")
                tr.text = ""
        unfinished_ts = root / "unfinished.ts"
        tree2.write(unfinished_ts, encoding="utf-8", xml_declaration=True)
        regen3 = root / "neg3_regen.ts"
        shutil.copyfile(unfinished_ts, regen3)
        run_lupdate(lupdate, ["src/fake"], regen3, root)
        failures3, _ = compare(parse_ts(unfinished_ts), parse_ts(regen3), 0)
        detected3 = any("unfinished in tracked" in f for f in failures3)
        print("selftest negative (unfinished undetected=BAD):",
              "PASS (detected)" if detected3 else "FAIL (missed)")
        ok = ok and detected3

    print("SELFTEST:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--repo-root", default=None,
                    help="repository root (default: parent of this script's dir)")
    ap.add_argument("--lupdate", default=None, help="lupdate binary path")
    ap.add_argument("--ts", default=None,
                    help="tracked .ts (default: <root>/resources/translations/sicnu_zh_CN.ts)")
    ap.add_argument("--baseline-tolerance", type=int, default=0,
                    help="allowed number of unfinished entries in the tracked .ts")
    ap.add_argument("--dirs", nargs="+", default=None,
                    help="override the scanned source dirs (default: parsed "
                         "from the sicnu_i18n_update target in CMakeLists.txt)")
    ap.add_argument("--selftest", action="store_true",
                    help="run constructive positive/negative fixtures and exit")
    args = ap.parse_args()

    lupdate = find_lupdate(args.lupdate)
    if not lupdate:
        print("ERROR: no lupdate binary found (tried --lupdate, $LUPDATE, "
              + ", ".join(LUPDATE_CANDIDATES) + ", PATH)", file=sys.stderr)
        return 2

    if args.selftest:
        return selftest(lupdate)

    repo_root = Path(args.repo_root or Path(__file__).resolve().parent.parent)
    ts_path = Path(args.ts) if args.ts else (
        repo_root / "resources" / "translations" / "sicnu_zh_CN.ts")
    if not ts_path.is_file():
        print(f"ERROR: tracked .ts not found: {ts_path}", file=sys.stderr)
        return 2

    if args.dirs:
        dirs = args.dirs
    else:
        dirs = lupdate_dirs_from_cmake(repo_root)
        if dirs is None:
            # Fail loud (review R1 P2): silently falling back to
            # DEFAULT_LUPDATE_DIRS could let a reworded sicnu_i18n_update
            # target drift out of scope and the gate report a false PASS on
            # a stale directory list.
            print("ERROR: cannot parse the sicnu_i18n_update COMMAND line in "
                  f"{repo_root / 'CMakeLists.txt'} — refusing to guess the "
                  "lupdate scope; fix the parser or pass --dirs",
                  file=sys.stderr)
            return 2
    missing = [d for d in dirs if not (repo_root / d).is_dir()]
    if missing:
        print(f"ERROR: scanned directories missing under {repo_root}: {missing}",
              file=sys.stderr)
        return 2
    print(f"lupdate dirs (from CMakeLists sicnu_i18n_update): {' '.join(dirs)}")

    return gate(repo_root, lupdate, ts_path, dirs, args.baseline_tolerance)


if __name__ == "__main__":
    sys.exit(main())
