#!/usr/bin/env bash
# scripts/local-gate.sh — one-command local gate (GOAL 05 WP D).
#
# Bundles everything a host can check locally before opening a PR, under the
# repo's hard resource rules (CMAKE_BUILD_PARALLEL_LEVEL=2, ctest -j1, the
# linux-dev preset). No CI: every check runs here, every result prints here.
#
#   scripts/local-gate.sh --fast          # configured build of the AFFECTED targets
#                                         # + targeted test families + Node suite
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
#
# Exit codes: 0 = all executed checks passed · 1 = at least one check failed ·
# 2 = usage error. A check whose tool is unavailable on this host prints
# "not-executed" as its own line and does NOT change the exit code — it is
# never silently dropped.
#
# Budget: --fast is expected to finish within ~20 minutes on the shared dev
# host (preset parallelism 2, ctest -j1).
set -u

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT" || exit 2

MODE=""
TESTS_OVERRIDE=""
TARGETS_OVERRIDE=""
SKIP_STEPS=""
FAILED_STEPS=""
declare -a SUMMARY_ORDER=()
declare -A SUMMARY_STATE=()

usage() {
  sed -n '2,30p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
  exit 2
}

while [ $# -gt 0 ]; do
  case "$1" in
    --fast) MODE="fast"; shift ;;
    --full) MODE="full"; shift ;;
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
  else
    if [ -z "$TARGETS_OVERRIDE" ]; then
      # Consumers of every --fast step: the ctest families' binaries, the CLI
      # binary the python e2e drives and the MCP host the node e2e drives.
      # The GUI app binary feeds no gate step and costs the whole app shell.
      TARGETS_OVERRIDE="test_run_history_cross_project test_run_record_export cli_history_export_fixture test_run_history_dialog test_run_rerun test_run_record test_run_record_store cli_history_fixture test_theme_selector_parity sicnu_geo_rs_cli surface_mcp_host"
    fi
    BUILD_ARGS=( --target $TARGETS_OVERRIDE )
    note "affected targets: $TARGETS_OVERRIDE"
  fi
  echo "[gate] build: cmake --build --preset $PRESET (parallelism $CMAKE_BUILD_PARALLEL_LEVEL)"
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
  if cmake --build --preset "$PRESET" "${BUILD_ARGS[@]}" -- -j"$JOBS" > /tmp/local-gate-$$-build.log 2>&1; then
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
  echo "[gate] ctest: QT_QPA_PLATFORM=offscreen ctest --preset $PRESET -j1 -R '$TEST_REGEX'"
  # Empty-selection guard FIRST (GOAL completion gate 4): a selection that
  # matches zero tests is a mistake, never a pass.
  MATCHES=$( QT_QPA_PLATFORM=offscreen ctest --preset "$PRESET" -N -R "$TEST_REGEX" 2>/dev/null | grep -c 'Test *#' )
  if [ "${MATCHES:-0}" -eq 0 ]; then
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
  note "not-executed: node unavailable on this host"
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

  # model-runtime-lifecycle has an explicit locked-node_modules prerequisite.
  # Run it when that prerequisite is demonstrably present; otherwise report
  # the optional check as not-executed instead of turning every standard host
  # red for missing environment setup (#2967).
  LIFECYCLE=pi/product-runtime/test/model-runtime-lifecycle.test.mjs
  if [ -f "$LIFECYCLE" ]; then
    NODE_MODULES_ROOT="${SICNU_TEST_PI_NODE_MODULES:-}"
    if [ -n "$NODE_MODULES_ROOT" ]; then
      case "$NODE_MODULES_ROOT" in
        /*) ;;
        *) NODE_MODULES_ROOT="" ;;
      esac
      if [ -z "$NODE_MODULES_ROOT" ] || [ ! -d "$NODE_MODULES_ROOT" ]; then
        fail node
        note "model-runtime-lifecycle: FAIL (SICNU_TEST_PI_NODE_MODULES is not an absolute existing directory)"
      elif SICNU_TEST_PI_NODE_MODULES="$NODE_MODULES_ROOT" node --test "$LIFECYCLE" >> "$NODE_LOG" 2>&1; then
        note "model-runtime-lifecycle: PASS (included per GOAL 05 WP C)"
      else
        fail node
        note "model-runtime-lifecycle: FAIL"
      fi
    else
      for candidate in \
        build-stages/pi-sdk/libexec/sicnu-geo-rs/pi-agent/node_modules \
        .build/release-package/libexec/sicnu-geo-rs/pi-agent/node_modules \
        vendor/pi/node_modules; do
        if [ -d "$candidate" ]; then
          NODE_MODULES_ROOT="$PWD/$candidate"
          break
        fi
      done
      if [ -z "$NODE_MODULES_ROOT" ]; then
        note "model-runtime-lifecycle: not-executed (locked node_modules unavailable; set SICNU_TEST_PI_NODE_MODULES)"
      elif SICNU_TEST_PI_NODE_MODULES="$NODE_MODULES_ROOT" node --test "$LIFECYCLE" >> "$NODE_LOG" 2>&1; then
        note "model-runtime-lifecycle: PASS (included per GOAL 05 WP C)"
      else
        fail node
        note "model-runtime-lifecycle: FAIL"
      fi
    fi
  else
    note "model-runtime-lifecycle: not-executed (test file absent)"
  fi
fi

# ── step 5: translation freshness ─────────────────────────────────────────
if skipped translations; then
  skip_step translations
elif ! command -v python3 >/dev/null 2>&1; then
  notexec translations
  note "not-executed: python3 unavailable on this host"
else
  echo "[gate] translations: python scripts/check_translation_freshness.py --repo-root ."
  if python3 scripts/check_translation_freshness.py --repo-root . > /tmp/local-gate-i18n.log 2>&1; then
    pass translations
  else
    fail translations
    tail -10 /tmp/local-gate-i18n.log | sed 's/^/[gate]     /'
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
echo "[gate] exit=$STATUS (0 all passed / 1 failures / 2 usage)"
exit "$STATUS"
