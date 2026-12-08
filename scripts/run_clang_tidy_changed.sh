#!/usr/bin/env bash
# scripts/run_clang_tidy_changed.sh — changed-files clang-tidy lane (#706).
#
# The repo ships a targeted .clang-tidy (12 checks aimed at exactly the bug
# classes hand-fixed in #610-#658), but nothing ever ran it. This lane lints
# ONLY C/C++ files changed relative to a base ref, so a full-tree tidy run
# (hours on the QGIS-scale sources) is never needed.
#
# Usage: run_clang_tidy_changed.sh [base-ref] [build-dir]
#   base-ref   git ref to diff against (default: origin/master; falls back
#              to HEAD~1 when the ref does not exist locally)
#   build-dir  configured build tree supplying compile_commands.json
#              (default: build)
#
# The script degrades to a no-op (exit 0) when clang-tidy is missing or no
# compile_commands.json is available, so it is safe to wire as a CI step.
set -u

BASE_REF="${1:-origin/master}"
BUILD_DIR="${2:-build}"

cd "$(git rev-parse --show-toplevel)" || exit 1

if ! command -v clang-tidy >/dev/null 2>&1; then
  echo "[clang-tidy-lane] clang-tidy not found — skipping (apt install clang-tidy)" >&2
  exit 0
fi

if [ ! -f "${BUILD_DIR}/compile_commands.json" ]; then
  echo "[clang-tidy-lane] no ${BUILD_DIR}/compile_commands.json — skipping (configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)" >&2
  exit 0
fi

if ! git rev-parse --verify --quiet "${BASE_REF}" >/dev/null; then
  echo "[clang-tidy-lane] base ref '${BASE_REF}' not found locally — falling back to HEAD~1" >&2
  BASE_REF="HEAD~1"
fi
if ! git rev-parse --verify --quiet "${BASE_REF}" >/dev/null; then
  # Fail closed: diffing an unresolvable ref would print "nothing to lint"
  # and exit 0 — a silent pass on a gate that is supposed to block (#1495).
  echo "[clang-tidy-lane] ERROR: neither the requested base nor HEAD~1 resolves; refusing to silently pass" >&2
  exit 2
fi

# #1683: diff from the MERGE-BASE, not the base ref's tip. Diffing vs
# origin/master's tip makes every agent/** push that is behind master lint
# OTHER people's master changes too, and a master push diffs to itself and
# no-ops. The merge-base is exactly "what this branch changed". On shallow
# checkouts where the common ancestor is not fetched, merge-base fails and we
# fall back to the old tip diff (loudly) — no worse than before.
MERGE_BASE="$(git merge-base HEAD "${BASE_REF}" 2>/dev/null || true)"
if [ -n "${MERGE_BASE}" ]; then
  DIFF_BASE="${MERGE_BASE}"
  BASE_MODE="merge-base ${MERGE_BASE} (own changes only)"
else
  DIFF_BASE="${BASE_REF}"
  BASE_MODE="${BASE_REF} tip (shallow history — merge-base unavailable; changes others landed on the base may be included)"
  echo "[clang-tidy-lane] WARNING: no merge-base with ${BASE_REF} — ${BASE_MODE}" >&2
fi
RAW_FILES="$(git diff --name-only --diff-filter=ACMR "${DIFF_BASE}" -- '*.cpp' '*.cc' '*.cxx' '*.h' '*.hpp')"
# compile_commands.json contains translation units, not headers. Split the raw
# diff before filtering so a header-only change neither disappears nor leaves
# the changed-header filter permanently empty.
CHANGED_HEADERS="$(printf '%s\n' "${RAW_FILES}" | grep -E '\.(h|hpp)$' || true)"
CHANGED_SOURCES="$(printf '%s\n' "${RAW_FILES}" | grep -E '\.(cpp|cc|cxx)$' || true)"
# Lint only implementation files this configured build tree can actually
# compile: optional targets (Python host, platform-specific tests) are not
# always present in compile_commands.json, and clang-tidy would otherwise fail
# the changed-file gate on a missing header/unknown flag instead of linting
# the diff. A filter failure is not "no changes": fail closed.
if ! FILES="$(printf '%s\n' "${CHANGED_SOURCES}" | python3 -c 'import json, os, sys
db = json.load(open(sys.argv[1], encoding="utf-8"))
known = {os.path.abspath(entry["file"]) for entry in db}
for line in sys.stdin:
    path = line.strip()
    if path and os.path.abspath(path) in known:
        print(path)' "${BUILD_DIR}/compile_commands.json")"; then
  echo "[clang-tidy-lane] ERROR: compile_commands filter failed; refusing to silently pass" >&2
  exit 2
fi
LINT_FILES="${FILES}"
if [ -n "${CHANGED_HEADERS}" ]; then
  if [ -n "${LINT_FILES}" ]; then
    LINT_FILES="${LINT_FILES}"$'\n'"${CHANGED_HEADERS}"
  else
    LINT_FILES="${CHANGED_HEADERS}"
  fi
fi
if [ -z "${LINT_FILES}" ]; then
  echo "[clang-tidy-lane] no changed C++ files with lintable translation units vs ${BASE_MODE} — nothing to lint"
  exit 0
fi

echo "[clang-tidy-lane] linting changed files vs ${BASE_MODE}:"
echo "${LINT_FILES}"
# .clang-tidy's HeaderFilterRegex 'src/.*' matches ANY path containing
# "/src/" — including the build tree's fetched third parties
# (build*/_deps/catch2-src/src/...) and vendored refs/qgis/src/... With the
# gate blocking (#1495) that would fail PRs on Catch2's own macro debt, i.e.
# legacy flooding through the header path. #1683/#1696 follow-up: an
# unchanged-headers loophole remained — any ^ROOT/src/ header included by a
# changed TU could block, contradicting the lane's own contract ("lints ONLY
# files changed ... legacy backlog outside the diff cannot flood the gate",
# see header). The filter is now built from the CHANGED header files
# themselves: main-file diagnostics (the changed .cpp/.h files) are always
# reported regardless; changed headers stay linted; unchanged legacy headers
# cannot block a diff that merely includes them.
# Anchor on BOTH the logical and the physical checkout root: clang's
# diagnostic paths follow the include-resolution spelling, which in a
# symlinked checkout may be either (review P2-4). The escape class covers
# every ERE metacharacter so a path with + ? ( ) | { } cannot invalidate the
# regex.
escape_ere() { printf '%s' "$1" | sed 's/[][\\.^$*+?(){}|]/\\&/g'; }
root_alternation() {
  ROOT_LOGICAL="$(pwd)"
  ROOT_PHYSICAL="$(pwd -P)"
  if [ "${ROOT_LOGICAL}" = "${ROOT_PHYSICAL}" ]; then
    printf '%s' "$(escape_ere "${ROOT_LOGICAL}")"
  else
    printf '(%s|%s)' "$(escape_ere "${ROOT_LOGICAL}")" "$(escape_ere "${ROOT_PHYSICAL}")"
  fi
}
if [ -n "${CHANGED_HEADERS}" ]; then
  ROOT_RE="$(root_alternation)"
  HEADER_FILTER="^${ROOT_RE}/($(printf '%s\n' "${CHANGED_HEADERS}" | while IFS= read -r f; do escape_ere "${f}"; done | paste -sd '|' -))$"
  echo "[clang-tidy-lane] header-filter: changed headers only ($(printf '%s\n' "${CHANGED_HEADERS}" | wc -l | tr -d ' ') entries; anchor follows compile_commands' absolute include spelling)" >&2
else
  # No changed headers: impossible filter, header diagnostics cannot fire.
  HEADER_FILTER='^$'
  echo "[clang-tidy-lane] header-filter: none (no changed .h/.hpp — anchor is a full abs path per compile_commands; if a future generator emits relative -I spellings this filter will silently match nothing)" >&2
fi
# Python-embedding TUs include <Python.h>, but CMake's compile_commands only
# carries that include directory for the real Python target. clang-tidy is
# invoked with the whole changed-file list and otherwise reports a spurious
# clang-diagnostic-error for Python.h on those TUs. Supply the interpreter's
# include directory as an extra compiler argument when it exists.
PYTHON_INCLUDE="$(python3 -c 'import sysconfig; print(sysconfig.get_paths()["include"])' 2>/dev/null || true)"
EXTRA_ARGS=()
if [ -n "${PYTHON_INCLUDE}" ] && [ -d "${PYTHON_INCLUDE}" ]; then
  EXTRA_ARGS+=( "--extra-arg=-I${PYTHON_INCLUDE}" )
fi
# jsoncpp headers live under a non-default include dir (e.g.
# /usr/include/jsoncpp) so #include <json/json.h> resolves. compile_commands
# carries this for TUs that link jsoncpp, but changed headers linted as main
# files otherwise fail with clang-diagnostic-error 'json/json.h' file not found.
JSONCPP_INCLUDE=""
if [ -f /usr/include/jsoncpp/json/json.h ]; then
  JSONCPP_INCLUDE="/usr/include/jsoncpp"
elif [ -f /usr/local/include/jsoncpp/json/json.h ]; then
  JSONCPP_INCLUDE="/usr/local/include/jsoncpp"
else
  JSONCPP_PKG_INCLUDE="$(pkg-config --variable=includedir jsoncpp 2>/dev/null || true)"
  if [ -n "${JSONCPP_PKG_INCLUDE}" ]; then
    if [ -f "${JSONCPP_PKG_INCLUDE}/json/json.h" ]; then
      JSONCPP_INCLUDE="${JSONCPP_PKG_INCLUDE}"
    elif [ -f "${JSONCPP_PKG_INCLUDE}/jsoncpp/json/json.h" ]; then
      JSONCPP_INCLUDE="${JSONCPP_PKG_INCLUDE}/jsoncpp"
    fi
  fi
fi
if [ -n "${JSONCPP_INCLUDE}" ]; then
  EXTRA_ARGS+=( "--extra-arg=-I${JSONCPP_INCLUDE}" )
fi
# #2004-follow-up: --removed-arg only exists in clang-tidy 20+ (LLVM 20,
# 2025). The CI lane installs the distro clang-tidy (LLVM 18 on
# ubuntu-24.04), where the option itself is an "Unknown command line
# argument" and the whole lane dies before linting anything. Detect support
# once; on older clang-tidy strip the GCC-only flag from a filtered copy of
# the compile database instead (absolute paths are preserved, so clang-tidy
# resolves the same sources).
#
# Headers have no compile_commands entries of their own. When headers changed,
# write a copy of the database with one synthetic entry per header cloned
# from an implementation TU that includes it when one can be identified,
# otherwise from the nearest/best-matching TU. That keeps LLVM 18 able to
# lint a header-only diff instead of silently selecting nothing.
REMOVED_ARGS=()
TIDY_DB_DIR="${BUILD_DIR}"
DROP_MNO=0
if clang-tidy --help 2>&1 | grep -q -- '--removed-arg='; then
  REMOVED_ARGS+=( "--removed-arg=-mno-direct-extern-access" )
else
  echo "[clang-tidy-lane] clang-tidy lacks --removed-arg — filtering -mno-direct-extern-access from a compile-database copy" >&2
  DROP_MNO=1
fi
if [ -n "${CHANGED_HEADERS}" ] || [ "${DROP_MNO}" = "1" ]; then
  TIDY_DB_DIR="$(mktemp -d)"
  printf '%s\n' "${CHANGED_HEADERS}" > "${TIDY_DB_DIR}/changed-headers.txt"
  if ! python3 - "${BUILD_DIR}/compile_commands.json" "${TIDY_DB_DIR}/compile_commands.json" "${DROP_MNO}" "${TIDY_DB_DIR}/changed-headers.txt" <<'PYEOF'
import json
import os
import re
import shlex
import sys

src, dst, drop_flag, headers_path = sys.argv[1:5]
with open(src, encoding="utf-8") as fh:
    db = json.load(fh)

drop = {"-mno-direct-extern-access"} if drop_flag == "1" else set()


def split_command(command):
    try:
        return shlex.split(command)
    except ValueError:
        return command.split()


if drop:
    for entry in db:
        if "command" in entry:
            tokens = [tok for tok in split_command(entry["command"]) if tok not in drop]
            entry["command"] = shlex.join(tokens)
        if "arguments" in entry:
            entry["arguments"] = [tok for tok in entry["arguments"] if tok not in drop]

with open(headers_path, encoding="utf-8") as fh:
    headers = [line.strip() for line in fh if line.strip()]


def absolute_entry_file(entry):
    path = entry.get("file", "")
    if not path:
        return ""
    if not os.path.isabs(path):
        path = os.path.join(entry.get("directory", os.getcwd()), path)
    return os.path.abspath(path)


def common_length(left, right):
    try:
        return len(os.path.commonpath((left, right)))
    except ValueError:
        return 0


include_pattern = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]')
include_cache = {}


def include_list(path):
    if path in include_cache:
        return include_cache[path]
    includes = []
    try:
        with open(path, encoding="utf-8", errors="ignore") as fh:
            for line in fh:
                if "include" not in line:
                    continue
                match = include_pattern.match(line)
                if match:
                    includes.append(match.group(1))
    except OSError:
        pass
    include_cache[path] = includes
    return includes


def include_score(include, header_rel):
    include = include.replace("\\", "/")
    header_rel = header_rel.replace("\\", "/")
    while include.startswith("./"):
        include = include[2:]
    if not include:
        return 0
    if include == header_rel or include.endswith("/" + header_rel):
        return 1000 + len(include)
    if header_rel.endswith("/" + include):
        # A basename-only include is useful evidence, but a longer path suffix
        # is stronger because same-named headers exist in a QGIS-scale tree.
        return (100 if "/" in include else 20) + len(include)
    return 0


def direct_include_score(source_path, header_rel):
    return max((include_score(include, header_rel) for include in include_list(source_path)), default=0)


def input_index(tokens, entry, donor_path):
    directory = entry.get("directory", os.getcwd())
    raw_file = entry.get("file", "")

    def matches(token):
        if token == donor_path or token == raw_file:
            return True
        if token.startswith("-"):
            return False
        candidate = token if os.path.isabs(token) else os.path.join(directory, token)
        return os.path.abspath(candidate) == donor_path

    for index, token in enumerate(tokens[:-1]):
        if token == "-c" and matches(tokens[index + 1]):
            return index + 1
    for index in range(len(tokens) - 1, -1, -1):
        if matches(tokens[index]):
            return index
    return -1


def clone_for_header(donor, donor_path, header_path, serial):
    clone = dict(donor)
    arguments_mode = "arguments" in donor and "command" not in donor
    if arguments_mode:
        tokens = list(donor["arguments"])
    elif "command" in donor:
        tokens = split_command(donor["command"])
    else:
        raise ValueError("donor compile entry has neither command nor arguments")

    index = input_index(tokens, donor, donor_path)
    if index < 0:
        raise ValueError("donor compile command does not name its input file")
    tokens[index] = header_path
    # A .h input is ambiguous to some compiler drivers even when the donor TU
    # is C++; make the language explicit at the position where it applies.
    tokens[index:index] = ["-x", "c++"]
    if arguments_mode:
        clone["arguments"] = tokens
    else:
        clone["command"] = shlex.join(tokens)
    clone["file"] = header_path
    if isinstance(clone.get("output"), str):
        clone["output"] = f"{clone['output']}.clang-tidy-header-{serial}.o"
    return clone


if headers:
    source_entries = []
    for entry in db:
        path = absolute_entry_file(entry)
        if path.lower().endswith((".cpp", ".cc", ".cxx")):
            source_entries.append((entry, path))
    if not source_entries:
        print("[clang-tidy-lane] no implementation TUs in compile_commands for header interpolation", file=sys.stderr)
        sys.exit(2)

    errors = []
    for serial, header in enumerate(headers):
        header_path = os.path.abspath(header)
        header_dir = os.path.dirname(header_path)
        header_stem = os.path.splitext(os.path.basename(header_path))[0].lower()
        donor_pair = None
        donor_key = (-1, -1, -1)
        for candidate in source_entries:
            candidate_dir = os.path.dirname(candidate[1])
            candidate_stem = os.path.splitext(os.path.basename(candidate[1]))[0].lower()
            key = (
                direct_include_score(candidate[1], header),
                common_length(header_dir, candidate_dir),
                int(candidate_stem == header_stem),
            )
            if key > donor_key:
                donor_key = key
                donor_pair = candidate
        try:
            db.append(clone_for_header(donor_pair[0], donor_pair[1], header_path, serial))
        except (TypeError, ValueError) as exc:
            errors.append(f"{header}: {exc}")
    if errors:
        for error in errors:
            print(f"[clang-tidy-lane] cannot synthesize compile command for {error}", file=sys.stderr)
        sys.exit(2)
    print(f"[clang-tidy-lane] added {len(headers)} synthetic header compile command(s)", file=sys.stderr)

with open(dst, "w", encoding="utf-8") as fh:
    json.dump(db, fh)
PYEOF
  then
    echo "[clang-tidy-lane] ERROR: could not prepare the clang-tidy compile database; refusing to silently pass" >&2
    exit 2
  fi
fi
# shellcheck disable=SC2086 — filenames from git cannot contain spaces here
# (repo convention); xargs keeps the invocation one process per batch.
echo "${LINT_FILES}" | xargs clang-tidy -p "${TIDY_DB_DIR}" --warnings-as-errors='*' \
  "${REMOVED_ARGS[@]}" \
  "${EXTRA_ARGS[@]}" --header-filter="${HEADER_FILTER}"
