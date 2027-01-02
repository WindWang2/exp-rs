#!/usr/bin/env bash
# scripts/local-gate.sh — one-command local gate (GOAL 05 WP D).
#
# Bundles everything a host can check locally before opening a PR, under the
# repo's hard resource rules (CMAKE_BUILD_PARALLEL_LEVEL=2, ctest -j1, the
# linux-dev preset). No CI: every check runs here, every result prints here.
#
#   scripts/local-gate.sh --fast          # configured build of the AFFECTED targets
#                                         # (default consumers ∪ targets derived from
#                                         # the current changes; --targets overrides) +
#                                         # targeted test families + Node suite
#                                         # + translation freshness + indeterminate-word
#                                         # + .github zero-diff assertions
#   scripts/local-gate.sh --full          # additionally builds ALL and runs the WHOLE ctest suite
#   scripts/local-gate.sh --fast --targets 'a b c'
#                                         # overrides the affected-target list
#   scripts/local-gate.sh --fast --tests '<ctest -R regex>'
#                                         # overrides the default test selection;
#                                         # a selection that matches NOTHING fails
#                                         # the gate (empty selection never passes)
#   scripts/local-gate.sh --skip <step>   # skip one step (configure|build|ctest|
#                                         # node|translations|words|github).
#                                         # Operator-explicit choice — every
#                                         # skipped step prints SKIP; beware
#                                         # --skip build tests STALE artifacts
#   scripts/local-gate.sh --strict        # count not-executed steps as
#                                         # failures (default: they print
#                                         # not-executed and pass)
#
# Exit codes: 0 = all executed checks passed · 1 = at least one check failed ·
# 2 = usage error. A check whose tool is unavailable on this host prints
# "not-executed" as its own line and does NOT change the exit code — it is
# never silently dropped (--strict flips every not-executed into a failure).
#
# Budget: --fast is expected to finish within ~20 minutes on the shared dev
# host (preset parallelism 2, ctest -j1) while the derived target set stays
# near the default consumers; a track whose changes reach many targets takes
# proportionally longer (the derivation prints a size hint past 60 targets).
set -u

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT" || exit 2

MODE=""
TESTS_OVERRIDE=""
TARGETS_OVERRIDE=""
SKIP_STEPS=""
STRICT=0
FAILED_STEPS=""
declare -a SUMMARY_ORDER=()
declare -A SUMMARY_STATE=()

usage() {
  sed -n '2,38p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
  exit 2
}

while [ $# -gt 0 ]; do
  case "$1" in
    --fast) MODE="fast"; shift ;;
    --full) MODE="full"; shift ;;
    --strict) STRICT=1; shift ;;
    --tests)
      [ $# -ge 2 ] || usage
      TESTS_OVERRIDE="$2"; shift 2 ;;
    --tests=*) TESTS_OVERRIDE="${1#*=}"; shift ;;
    --targets)
      [ $# -ge 2 ] || usage
      TARGETS_OVERRIDE="$2"; shift 2 ;;
    --targets=*) TARGETS_OVERRIDE="${1#*=}"; shift ;;
    --skip)
      [ $# -ge 2 ] || usage
      SKIP_STEPS="${SKIP_STEPS:+$SKIP_STEPS,}$2"; shift 2 ;;
    --skip=*) SKIP_STEPS="${SKIP_STEPS:+$SKIP_STEPS,}${1#*=}"; shift ;;
    -h|--help) shift; usage ;;
    *) echo "[gate] unknown argument: $1" >&2; usage ;;
  esac
done
[ -n "$MODE" ] || usage

skipped() {
  local step="$1" entry
  local IFS=','
  for entry in $SKIP_STEPS; do
    [ "$entry" = "$step" ] && return 0
  done
  return 1
}

pass()  { SUMMARY_ORDER+=("$1"); SUMMARY_STATE["$1"]="PASS"; printf '[gate] %s: PASS\n' "$1"; }
notexec() { SUMMARY_ORDER+=("$1"); SUMMARY_STATE["$1"]="NOT-EXECUTED (accepted)"; printf '[gate] %s: not-executed (tool unavailable on this host)\n' "$1"; }
fail()  { SUMMARY_ORDER+=("$1"); SUMMARY_STATE["$1"]="FAIL"; FAILED_STEPS="$FAILED_STEPS $1"; printf '[gate] %s: FAIL\n' "$1"; }
note()  { printf '[gate]   %s\n' "$1"; }
skip_step() { SUMMARY_ORDER+=("$1"); SUMMARY_STATE["$1"]="SKIP"; printf '[gate] %s: SKIP (--skip)\n' "$1"; }

# ── resources (hard rules) ────────────────────────────────────────────────
export CMAKE_BUILD_PARALLEL_LEVEL=2
export CTEST_PARALLEL_LEVEL=1
PRESET="linux-dev"
BUILD_DIR="$REPO_ROOT/.build/$PRESET"

# ── step 1: configure ─────────────────────────────────────────────────────
if skipped configure; then
  skip_step configure
elif [ -f "$BUILD_DIR/CMakeCache.txt" ]; then
  pass configure
  note "already configured ($BUILD_DIR)"
else
  echo "[gate] configure: cmake --preset $PRESET"
  if cmake --preset "$PRESET" > /tmp/local-gate-$$-configure.log 2>&1; then
    pass configure
  else
    fail configure
    note "configure failed; tail of /tmp/local-gate-$$-configure.log:"
    tail -20 /tmp/local-gate-$$-configure.log | sed 's/^/[gate]     /'
  fi
fi

# ── step 2: build ─────────────────────────────────────────────────────────
if skipped build; then
  skip_step build
elif [ "${SUMMARY_STATE[configure]:-}" = "FAIL" ]; then
  fail build
  note "build skipped: configure failed"
else
  # GOAL wording: build the AFFECTED targets (--fast/--targets), not the
  # whole graph — a full build on the shared host costs hours per track.
  if [ "$MODE" = "full" ]; then
    BUILD_ARGS=()
    note "mode --full: building ALL targets"
  elif [ -n "$TARGETS_OVERRIDE" ]; then
    BUILD_ARGS=( --target $TARGETS_OVERRIDE )
    note "affected targets: $TARGETS_OVERRIDE (--targets override; derivation skipped)"
  else
    # L3 bootstrap (landing-verify-uncompiled-merges-202701): the build step
    # no longer trusts a hand-written list alone. Targets = DEFAULT_CONSUMERS
    # ∪ targets that compile a changed file, derived from the build tree's
    # own records (compile_commands.json for sources, ninja -t deps for
    # headers) by scripts/dev/affected_targets.py — which parses the
    # constant back out of THIS file, so the two cannot drift apart. This is
    # the hole that let #3050/#3051 land uncompiled: their new/affected
    # targets were not in the old hardcoded list, and a track had to
    # remember --targets by hand. A derivation error FAILS the build step —
    # it never silently falls back to the consumer list alone.
    DEFAULT_CONSUMERS="test_run_history_cross_project test_run_record_export cli_history_export_fixture test_run_history_dialog test_run_rerun test_run_record test_run_record_store cli_history_fixture test_theme_selector_parity sicnu_geo_rs_cli surface_mcp_host test_cli_history_dispatch"
    AT_ERR="/tmp/local-gate-$$-affected-targets.log"
    AT_RC=0
    BUILD_TARGETS=""
    if ! command -v python3 >/dev/null 2>&1; then
      AT_RC=127
      echo "affected-targets: ERROR: python3 unavailable on this host — derivation cannot run (pass --targets explicitly to skip derivation)" > "$AT_ERR"
    else
      AT_BASE="$(git -C "$REPO_ROOT" merge-base HEAD origin/master 2>/dev/null || true)"
      if [ -n "$AT_BASE" ]; then
        BUILD_TARGETS="$(python3 "$REPO_ROOT/scripts/dev/affected_targets.py" --build "$BUILD_DIR" --base "$AT_BASE" 2>"$AT_ERR")" && AT_RC=0 || AT_RC=$?
      else
        note "affected-targets: origin/master not resolvable — working-tree changes only"
        BUILD_TARGETS="$(python3 "$REPO_ROOT/scripts/dev/affected_targets.py" --build "$BUILD_DIR" 2>"$AT_ERR")" && AT_RC=0 || AT_RC=$?
      fi
    fi
    if [ "$AT_RC" -ne 0 ] || [ -z "$BUILD_TARGETS" ]; then
      fail build
      note "affected-target derivation failed (exit ${AT_RC:-unknown}) — build step FAIL, no fallback to the default list (fail-closed)"
      head -10 "$AT_ERR" | sed 's/^/[gate]     /'
      BUILD_ARGS=()
      DERIVATION_FAILED=1
    else
      grep '^affected-targets:' "$AT_ERR" | head -10 | sed 's/^/[gate]   /'
      grep -v '^affected-targets:' "$AT_ERR" | head -10 | sed 's/^/[gate]     /'
      BUILD_ARGS=( --target $BUILD_TARGETS )
      note "affected targets (derived): $BUILD_TARGETS"
    fi
  fi
  if [ "${DERIVATION_FAILED:-0}" != "1" ]; then
    echo "[gate] build: cmake --build --preset $PRESET (parallelism $CMAKE_BUILD_PARALLEL_LEVEL)"
  fi
  # Resource guard: drop to -j1 when RSS > 70% or load > 1.5x cores; both
  # triggers are measurable on Linux here. On hosts where they are not, -j2
  # runs unconditionally (recorded by the caller track, not silently here).
  JOBS=2
  if command -v free >/dev/null 2>&1 && [ -r /proc/loadavg ]; then
    MEM_TOTAL_KB=$(awk '/MemTotal/{print $2}' /proc/meminfo)
    MEM_USED_KB=$(awk '/MemAvailable/{available=$2} /MemTotal/{total=$2} END{print total-available}' /proc/meminfo)
    LOAD1=$(awk '{print int($1)}' /proc/loadavg)
    CORES=$(nproc)
    if [ "$MEM_TOTAL_KB" -gt 0 ] && [ $(( MEM_USED_KB * 100 )) -gt $(( MEM_TOTAL_KB * 70 )) ]; then
      JOBS=1; note "resource guard: RSS > 70% -> -j1"
    elif [ "$CORES" -gt 0 ] && [ "$LOAD1" -gt $(( CORES * 3 / 2 )) ]; then
      JOBS=1; note "resource guard: load > 1.5x cores -> -j1"
    fi
  fi
  if [ "${DERIVATION_FAILED:-0}" = "1" ]; then
    : # build already failed above with the derivation reason; nothing to run
  elif cmake --build --preset "$PRESET" ${BUILD_ARGS[@]+"${BUILD_ARGS[@]}"} -- -j"$JOBS" > /tmp/local-gate-$$-build.log 2>&1; then
    pass build
  else
    fail build
    note "build failed; tail of /tmp/local-gate-$$-build.log:"
    grep -E "error:|FAILED:" /tmp/local-gate-$$-build.log | head -20 | sed 's/^/[gate]     /'
  fi
fi

# ── step 3: targeted ctest ────────────────────────────────────────────────
# Default families: the run-history surface this gate was born from plus the
# token-parity smoke; --tests overrides wholesale.
DEFAULT_TESTS='test_run_record|test_run_record_store|test_run_history|test_run_rerun|test_run_history_cross_project|test_run_record_export|cli_history_export|cli_history|test_theme_selector_parity'
if [ -n "$TESTS_OVERRIDE" ]; then
  TEST_REGEX="$TESTS_OVERRIDE"
else
  TEST_REGEX="$DEFAULT_TESTS"
fi
if skipped ctest; then
  skip_step ctest
elif [ "${SUMMARY_STATE[build]:-}" = "FAIL" ] || [ "${SUMMARY_STATE[configure]:-}" = "FAIL" ]; then
  fail ctest
  note "ctest skipped: build did not succeed"
else
  # GOAL-02 work package D (防复发): when a changed file is pinned by a test as
  # a source-contract string, those tests ride along in this run — the
  # recurring red shape #3016/#3019 kept re-discovering. The pinned-file →
  # test map is derived from the tests themselves at run time (no hand
  # registry). An explicit --tests overrides the selection wholesale and is
  # left alone. Pin tests whose binary is not built enter as their FAILING
  # <exe>_NOT_BUILT placeholder (fail closed: build them, then rerun); a
  # checker that cannot evaluate revokes a ctest PASS below.
  PIN_IMPACT_FAILED=0
  if [ -z "$TESTS_OVERRIDE" ]; then
    if ! command -v python3 >/dev/null 2>&1; then
      note "pin-impact: not-executed (python3 unavailable) — pinned-test impact NOT evaluated"
    else
      # Committed changes count too: the gate runs after the commit, and a
      # status-only view would switch the check off exactly then. Diff base =
      # merge-base with origin/master when it resolves; otherwise the
      # working tree alone (said out loud).
      PIN_IMPACT_BASE="$(git -C "$REPO_ROOT" merge-base HEAD origin/master 2>/dev/null || true)"
      PIN_IMPACT_DIFF_ARGS=()
      if [ -n "$PIN_IMPACT_BASE" ]; then
        PIN_IMPACT_DIFF_ARGS=(--diff "$PIN_IMPACT_BASE")
      else
        note "pin-impact: origin/master not resolvable — working-tree changes only"
      fi
      PIN_IMPACT_ERR="/tmp/local-gate-$$-pin-impact.log"
      PIN_IMPACT_FRAGMENT="$(python3 "$REPO_ROOT/scripts/dev/check_source_pin_impact.py" \
        --root "$REPO_ROOT" --build-dir "$BUILD_DIR" \
        ${PIN_IMPACT_DIFF_ARGS[@]+"${PIN_IMPACT_DIFF_ARGS[@]}"} --tests 2>"$PIN_IMPACT_ERR")" \
        && PIN_IMPACT_RC=0 || PIN_IMPACT_RC=$?
      if [ "$PIN_IMPACT_RC" -ne 0 ]; then
        # 3 = a pinning test cannot be run at all (UNMAPPED); 4 = selection
        # too large for one command line; anything else = checker failure.
        # All three mean the impact was NOT evaluated to a runnable selection.
        PIN_IMPACT_FAILED=1
        note "pin-impact: checker exit $PIN_IMPACT_RC — pinned-test impact NOT turned into a runnable selection"
        head -60 "$PIN_IMPACT_ERR" | sed 's/^/[gate]     /'
      elif [ -n "${PIN_IMPACT_FRAGMENT:-}" ]; then
        TEST_REGEX="${TEST_REGEX}|${PIN_IMPACT_FRAGMENT}"
        grep -m1 '^pin-impact:' "$PIN_IMPACT_ERR" | sed 's/^/[gate]   /'
        grep -vE '^pin-impact:' "$PIN_IMPACT_ERR" | head -40 | sed 's/^/[gate]     /'
      fi
    fi
  fi
  if [ "${#TEST_REGEX}" -gt 600 ]; then
    echo "[gate] ctest: QT_QPA_PLATFORM=offscreen ctest --preset $PRESET -j1 -R '${TEST_REGEX:0:300} …(+$(( ${#TEST_REGEX} - 300 )) chars, see pin-impact lines)'"
  else
    echo "[gate] ctest: QT_QPA_PLATFORM=offscreen ctest --preset $PRESET -j1 -R '$TEST_REGEX'"
  fi
  # Empty-selection guard FIRST (GOAL completion gate 4): a selection that
  # matches zero tests is a mistake, never a pass. A ctest -N that fails
  # outright (unconfigured/corrupt build tree) is a DIFFERENT failure and
  # gets its own diagnosis instead of masquerading as an empty selection
  # (review #2).
  CTEST_N_LOG=/tmp/local-gate-$$-ctest-n.log
  if QT_QPA_PLATFORM=offscreen ctest --preset "$PRESET" -N -R "$TEST_REGEX" > "$CTEST_N_LOG" 2>&1; then
    MATCHES=$( grep -c 'Test *#' "$CTEST_N_LOG" )
  else
    MATCHES=""
  fi
  if [ -z "$MATCHES" ]; then
    fail ctest
    note "ctest registry unavailable: ctest -N exited non-zero (build tree configured?)"
    tail -3 "$CTEST_N_LOG" | sed 's/^/[gate]     /'
  elif [ "$MATCHES" -eq 0 ]; then
    fail ctest
    note "空选择: the -R regex '$TEST_REGEX' matches 0 tests — refusing to pass"
  else
    note "matched $MATCHES test(s)"
    if QT_QPA_PLATFORM=offscreen ctest --preset "$PRESET" -j1 -R "$TEST_REGEX" \
        --output-on-failure > /tmp/local-gate-$$-ctest.log 2>&1; then
      pass ctest
    else
      fail ctest
      note "ctest failed; tail of /tmp/local-gate-$$-ctest.log:"
      grep -E "Failed|FAILED:|\*\*\*" /tmp/local-gate-$$-ctest.log | head -20 | sed 's/^/[gate]     /'
    fi
  fi
fi
# GOAL-02 D: a ctest PASS earned without evaluating pinned-test impact is not
# a pass. Flip the existing entry in place (a second fail ctest would print
# the step twice in the summary).
if [ "${PIN_IMPACT_FAILED:-0}" -ne 0 ] && [ "${SUMMARY_STATE[ctest]:-}" = "PASS" ]; then
  SUMMARY_STATE[ctest]="FAIL"
  FAILED_STEPS="$FAILED_STEPS ctest"
  note "ctest PASS revoked: the pin-impact checker failed (see pin-impact lines above)"
fi

# --full additionally runs the WHOLE suite after the targeted selection.
if [ "$MODE" = "full" ]; then
  if skipped ctest; then
    note "--full: ctest step skipped via --skip; full suite not run"
  elif [ "${SUMMARY_STATE[build]:-}" = "FAIL" ] || [ "${SUMMARY_STATE[configure]:-}" = "FAIL" ]; then
    fail ctest-full
    note "full ctest skipped: build did not succeed"
  else
    echo "[gate] ctest-full: the whole suite (SLOW; not part of --fast)"
    if QT_QPA_PLATFORM=offscreen ctest --preset "$PRESET" -j1 \
        --output-on-failure > /tmp/local-gate-$$-ctest-full.log 2>&1; then
      pass ctest-full
    else
      fail ctest-full
      grep -E "Failed|FAILED:|\*\*\*" /tmp/local-gate-$$-ctest-full.log | head -20 | sed 's/^/[gate]     /'
    fi
  fi
fi

# ── step 4: Node suite ────────────────────────────────────────────────────
if skipped node; then
  skip_step node
elif ! command -v node >/dev/null 2>&1; then
  notexec node
  note "not-executed: node unavailable on this host (incl. model-runtime-lifecycle)"
else
  echo "[gate] node: node --test --test-concurrency=1 pi/test/*.test.mjs"
  NODE_LOG=/tmp/local-gate-$$-node.log
  : > "$NODE_LOG"
  if node --test --test-concurrency=1 pi/test/*.test.mjs >> "$NODE_LOG" 2>&1; then
    pass node
  else
    fail node
    grep -E "^✖|fail [0-9]+|not ok" "$NODE_LOG" | head -20 | sed 's/^/[gate]     /'
  fi
  note "node suite: $(grep -E '^ℹ (tests|pass|fail|skipped)' "$NODE_LOG" | tr '\n' ' ')"

  # model-runtime-lifecycle pins the Pi SDK lifecycle contract (#11692). A
  # host without the locked node_modules stage has an unmet PREREQUISITE, not
  # a regression: the test prints a "# SKIP reason=prerequisite-unmet" marker
  # and exits 0, reported here as a skip — never a failure and never silent.
  # A non-zero exit is a real assertion failure and still fails the step.
  LIFECYCLE=pi/product-runtime/test/model-runtime-lifecycle.test.mjs
  if [ -f "$LIFECYCLE" ]; then
    LIFECYCLE_LOG=/tmp/local-gate-$$-lifecycle.log
    if node --test "$LIFECYCLE" > "$LIFECYCLE_LOG" 2>&1; then
      if grep -q "SKIP reason=prerequisite-unmet" "$LIFECYCLE_LOG"; then
        note "model-runtime-lifecycle: skipped (prerequisite SICNU_TEST_PI_NODE_MODULES unmet — reported, not failed)"
      else
        note "model-runtime-lifecycle: PASS (included per GOAL 05 WP C)"
      fi
    else
      fail node
      note "model-runtime-lifecycle: FAIL"
      grep -E "^✖|not ok" "$LIFECYCLE_LOG" | head -5 | sed 's/^/[gate]     /'
    fi
  else
    notexec node-lifecycle
    note "not-executed: model-runtime-lifecycle (test file not present in this tree)"
  fi
fi

# ── step 5: translation freshness ─────────────────────────────────────────
# The checker is the single source of truth for tool detection: its
# find_lupdate() resolves $LUPDATE first (no existence check), then fixed
# candidate paths, then PATH, and its documented environment-error exit (2)
# covers "no lupdate findable" plus unreadable inputs. Mapping exit 2 to
# not-executed here is therefore the whole "tool unavailable" contract —
# keeping a second candidate list in the gate would only drift from the
# checker's resolution order (review #2 P2).
if skipped translations; then
  skip_step translations
elif ! command -v python3 >/dev/null 2>&1; then
  notexec translations
  note "not-executed: python3 unavailable on this host"
else
  echo "[gate] translations: python scripts/check_translation_freshness.py --repo-root ."
  I18N_LOG=/tmp/local-gate-$$-i18n.log
  python3 scripts/check_translation_freshness.py --repo-root . > "$I18N_LOG" 2>&1
  I18N_RC=$?
  if [ "$I18N_RC" -eq 0 ]; then
    pass translations
  elif [ "$I18N_RC" -eq 2 ]; then
    notexec translations
    note "not-executed: checker environment error (exit 2); tail:"
    tail -3 "$I18N_LOG" | sed 's/^/[gate]     /'
  else
    fail translations
    tail -10 "$I18N_LOG" | sed 's/^/[gate]     /'
  fi
fi

# ── step 6: indeterminate words in the track's planning files ─────────────
# GOAL completion gate 9's assertion, over the track's own GOAL/PLAN/etc.
if skipped words; then
  skip_step words
else
  PLANNING_DIR=$( ls -d .planning/run-history-cross-project-and-bridge-sync-202612 2>/dev/null || true )
  if [ -z "$PLANNING_DIR" ]; then
    notexec words
    note "not-executed: no track planning directory found (outside a track worktree?)"
  else
    HITS=$( grep -E "尽量|适当|必要时|合理|充分|酌情" "$PLANNING_DIR"/*.md 2>/dev/null \
            | grep -vc "grep -E" )
    if [ "${HITS:-0}" -eq 0 ]; then
      pass words
    else
      fail words
      grep -E "尽量|适当|必要时|合理|充分|酌情" "$PLANNING_DIR"/*.md 2>/dev/null \
        | grep -v "grep -E" | head -10 | sed 's/^/[gate]     /'
    fi
  fi
fi

# ── step 7: .github zero-diff assertion ───────────────────────────────────
if skipped github; then
  skip_step github
else
  if ! git rev-parse --verify --quiet origin/master^{commit} >/dev/null; then
    fail github
    note "origin/master is unavailable; zero-diff assertion cannot be evaluated (fail-closed, #2975)"
  elif ! DIFF=$( git diff --name-only origin/master -- .github 2>/dev/null ); then
    fail github
    note "git diff against origin/master failed; zero-diff assertion cannot be evaluated"
  elif ! WORKTREE_DIFF=$( git status --porcelain -- .github 2>/dev/null ); then
    fail github
    note "git status for .github failed; zero-diff assertion cannot be evaluated"
  elif [ -z "$DIFF" ] && [ -z "$WORKTREE_DIFF" ]; then
    pass github
  else
    fail github
    printf '%s\n' "$DIFF" | head -10 | sed 's/^/[gate]     /'
    printf '%s\n' "$WORKTREE_DIFF" | head -10 | sed 's/^/[gate]     /'
  fi
fi

# ── summary ───────────────────────────────────────────────────────────────
echo "[gate] ── summary ──"
STATUS=0
for step in "${SUMMARY_ORDER[@]}"; do
  printf '[gate] %-14s %s\n' "$step" "${SUMMARY_STATE[$step]}"
done
if [ -n "$FAILED_STEPS" ]; then
  echo "[gate] failed steps:$FAILED_STEPS"
  STATUS=1
fi
if [ "$STRICT" = 1 ]; then
  NOTEXEC_STEPS=""
  for step in "${SUMMARY_ORDER[@]}"; do
    case "${SUMMARY_STATE[$step]}" in
      NOT-EXECUTED*) NOTEXEC_STEPS="$NOTEXEC_STEPS $step" ;;
    esac
  done
  if [ -n "$NOTEXEC_STEPS" ]; then
    echo "[gate] --strict: not-executed steps counted as failures:$NOTEXEC_STEPS"
    STATUS=1
  fi
fi
echo "[gate] exit=$STATUS (0 all passed / 1 failures / 2 usage)"
exit "$STATUS"
