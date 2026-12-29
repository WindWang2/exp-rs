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
# processes concurrently on the same tree. Both must exit 0 and produce
# byte-identical test lists. 20 rounds.
#
# Registered as LABELS SLOW — it deliberately races ctest, so nothing else
# may touch this build tree while it runs (same-tree single-ctest rule).
set -u

BUILD_DIR="${1:-$(pwd -P)}"
cd "$BUILD_DIR" || exit 2
CTEST="${CTEST:-ctest}"

ROUNDS="${ROUNDS:-20}"
TMPDIR_CONC="${TMPDIR:-/tmp}/catch-discovery-conc.$$"
mkdir -p "$TMPDIR_CONC"
trap 'rm -rf "$TMPDIR_CONC"' EXIT

fail=0
for round in $(seq 1 "$ROUNDS"); do
  # Invalidate the generated registries so both processes MUST run discovery
  # (Catch.cmake skips catch_discover_tests_impl while _tests.cmake is
  # newer than the binary and the include fragment).
  find tests -maxdepth 1 \( -name '*_tests.cmake' -o -name '*_tests-*.cmake' \) -delete 2>/dev/null

  "$CTEST" -N > "$TMPDIR_CONC/a.log" 2>&1 &
  a=$!
  "$CTEST" -N > "$TMPDIR_CONC/b.log" 2>&1 &
  b=$!
  wait "$a"; rca=$?
  wait "$b"; rcb=$?

  grep -E '^Test #|^Total Tests' "$TMPDIR_CONC/a.log" | sort > "$TMPDIR_CONC/a.list"
  grep -E '^Test #|^Total Tests' "$TMPDIR_CONC/b.log" | sort > "$TMPDIR_CONC/b.list"

  if [ "$rca" -ne 0 ] || [ "$rcb" -ne 0 ]; then
    echo "round $round: nonzero exit (a=$rca b=$rcb)"
    tail -3 "$TMPDIR_CONC/a.log"; tail -3 "$TMPDIR_CONC/b.log"
    fail=1
  fi
  if ! diff -u "$TMPDIR_CONC/a.list" "$TMPDIR_CONC/b.list" > "$TMPDIR_CONC/diff.txt"; then
    echo "round $round: test lists differ"
    head -10 "$TMPDIR_CONC/diff.txt"
    fail=1
  fi
  if grep -qE 'No tests were found|CMake Error' "$TMPDIR_CONC/a.log" "$TMPDIR_CONC/b.log"; then
    echo "round $round: discovery damage markers in ctest output"
    grep -hE 'No tests were found|CMake Error' "$TMPDIR_CONC/a.log" "$TMPDIR_CONC/b.log" | head -3
    fail=1
  fi
done

if [ "$fail" -eq 0 ]; then
  echo "PASS: $ROUNDS concurrent ctest -N rounds, exit 0 both, lists identical"
else
  echo "FAIL: concurrent discovery race observable"
fi
exit "$fail"
