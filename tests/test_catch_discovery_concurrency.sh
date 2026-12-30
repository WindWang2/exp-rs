#!/usr/bin/env bash
# test_catch_discovery_concurrency.sh — GOAL-02 I1 regression harness.
#
# PRE_TEST discovery regenerates every per-binary `<exe>_tests.cmake` inside
# each ctest process, so two concurrent ctest invocations on ONE build tree
# race writers against writers and readers (this burned #3002's baseline and
# invalidated #3019's attempt-1/attempt-2 full-suite runs). SicnuCatchAddTests
# must serialize the generation behind a lock and swap the registry file in
# atomically; this harness is the executable proof.
#
# Per round: drop the generated per-binary registries (the include fragments
# re-run catch_discover_tests_impl), then start TWO full `ctest -N`
# processes concurrently on the same tree. Both must exit 0, and both lists
# must be byte-identical to a SERIAL baseline taken before the rounds — equal
# to each other but both torn would still be damage. An empty list, or a
# round that regenerated no registry, proves nothing and fails the run.
#
# Registered as LABELS SLOW — it deliberately races ctest, so nothing else
# may touch this build tree while it runs (same-tree single-ctest rule).
#
# Usage: test_catch_discovery_concurrency.sh [BUILD_DIR]   (ROUNDS env, default 20)
set -u

BUILD_DIR="${1:-$(pwd -P)}"
cd "$BUILD_DIR" || exit 2
CTEST="${CTEST:-ctest}"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-offscreen}"

ROUNDS="${ROUNDS:-20}"
case "$ROUNDS" in
  *[!0-9]*|0|"") echo "FAIL: ROUNDS must be a positive integer (got '$ROUNDS')" >&2; exit 2 ;;
esac
# "00" passes the pattern above but numbers zero rounds (review 3-13).
if [ "$ROUNDS" -lt 1 ]; then echo "FAIL: ROUNDS must be >= 1 (got '$ROUNDS')" >&2; exit 2; fi
TMPDIR_CONC="$(mktemp -d "${TMPDIR:-/tmp}/catch-discovery-conc.XXXXXXXX")"
# A signal must not orphan the two ctest children (they would keep racing on
# the tree after the harness is gone); the tree itself self-heals — the next
# ctest -N regenerates whatever registry a killed round left deleted.
cleanup() { [ "${a:-}" ] && kill "$a" 2>/dev/null; [ "${b:-}" ] && kill "$b" 2>/dev/null
            rm -rf "$TMPDIR_CONC"; }
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

list_registries() { # every generated Catch2 registry in this build tree
  find . -name '*_tests.cmake' -o -name '*_tests-*.cmake' 2>/dev/null | grep -v '\.lock$'
}
list_names() { # the ctest -N lines that must be stable
  # ctest indents each entry by two spaces ("  Test #7: name"). Sorted, so the
  # comparison is order-insensitive: a torn registry changes WHICH names
  # exist, never their order.
  grep -E '^ *Test +#[0-9]+: ' "$1" | sed -E 's/^ *Test +#[0-9]+: //' | LC_ALL=C sort
}

# ── serial baseline: one uncontended discovery pass defines the truth ─────
find . \( -name '*_tests.cmake' -o -name '*_tests-*.cmake' \) ! -name '*.lock' -delete 2>/dev/null
if ! "$CTEST" -N > "$TMPDIR_CONC/base.log" 2>&1; then
  echo "FAIL: serial baseline ctest -N exited non-zero"
  tail -5 "$TMPDIR_CONC/base.log"
  exit 1
fi
list_names "$TMPDIR_CONC/base.log" > "$TMPDIR_CONC/base.list"
BASE_COUNT=$(grep -c . "$TMPDIR_CONC/base.list")
POINTS=$(list_registries | wc -l)
if [ "$BASE_COUNT" -eq 0 ] || [ "$POINTS" -eq 0 ]; then
  echo "FAIL: nothing to race — $BASE_COUNT test(s) listed, $POINTS registry(ies) generated (build the tree first)"
  exit 1
fi
echo "baseline: $BASE_COUNT test(s), $POINTS discovery point(s) per pass"

fail=0
for round in $(seq 1 "$ROUNDS"); do
  # Invalidate the generated registries so both processes MUST run discovery
  # (Catch.cmake skips catch_discover_tests_impl while _tests.cmake is
  # newer than the binary and the include fragment).
  find . \( -name '*_tests.cmake' -o -name '*_tests-*.cmake' \) ! -name '*.lock' -delete 2>/dev/null

  "$CTEST" -N > "$TMPDIR_CONC/a.log" 2>&1 &
  a=$!
  "$CTEST" -N > "$TMPDIR_CONC/b.log" 2>&1 &
  b=$!
  wait "$a"; rca=$?
  wait "$b"; rcb=$?
  regenerated=$(list_registries | wc -l)

  list_names "$TMPDIR_CONC/a.log" > "$TMPDIR_CONC/a.list"
  list_names "$TMPDIR_CONC/b.log" > "$TMPDIR_CONC/b.list"

  if [ "$rca" -ne 0 ] || [ "$rcb" -ne 0 ]; then
    echo "round $round: nonzero exit (a=$rca b=$rcb)"
    tail -3 "$TMPDIR_CONC/a.log"; tail -3 "$TMPDIR_CONC/b.log"
    fail=1
  fi
  if ! cmp -s "$TMPDIR_CONC/base.list" "$TMPDIR_CONC/a.list"; then
    echo "round $round: process A list differs from the serial baseline"
    diff "$TMPDIR_CONC/base.list" "$TMPDIR_CONC/a.list" | head -10
    fail=1
  fi
  if ! cmp -s "$TMPDIR_CONC/base.list" "$TMPDIR_CONC/b.list"; then
    echo "round $round: process B list differs from the serial baseline"
    diff "$TMPDIR_CONC/base.list" "$TMPDIR_CONC/b.list" | head -10
    fail=1
  fi
  if grep -qE 'No tests were found|CMake Error|Parse error|already exists' "$TMPDIR_CONC/a.log" "$TMPDIR_CONC/b.log"; then
    echo "round $round: discovery damage markers in ctest output"
    grep -hE 'No tests were found|CMake Error|Parse error|already exists' "$TMPDIR_CONC/a.log" "$TMPDIR_CONC/b.log" | head -3
    fail=1
  fi
  if [ "$regenerated" -ne "$POINTS" ]; then
    echo "round $round: $regenerated/$POINTS registries regenerated — discovery did not run for every binary"
    fail=1
  fi
done

if [ "$fail" -eq 0 ]; then
  echo "PASS: $ROUNDS concurrent ctest -N rounds x 2 processes over $POINTS discovery points ($BASE_COUNT tests): exit 0 both, lists identical to the serial baseline"
else
  echo "FAIL: concurrent discovery race observable"
fi
exit "$fail"
