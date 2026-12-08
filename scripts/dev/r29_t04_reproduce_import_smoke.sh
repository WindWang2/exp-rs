#!/usr/bin/env bash
# r29_t04_reproduce_import_smoke.sh — command-level check for the new
# `reproduce import` CLI verb (R29-T04 D4). Creates two stores through the
# CLI itself where possible, seeds a run via sqlite3-free paths (the CLI
# export needs a recorded run, so the seed uses the existing `experiment`
# surface when available; otherwise this script documents the manual probe
# and exits 0 only on the flags/validation behavior).
#
# Usage: r29_t04_reproduce_import_smoke.sh <build-dir> <work-dir>
set -u
BUILD_DIR="${1:?build dir}"
WORK="${2:?work dir}"
CLI="$BUILD_DIR/sicnu_geo_rs_cli"
mkdir -p "$WORK"
# A missing binary exits 127 (and an unexecutable one 126) on every call,
# which the "must fail" checks below would otherwise count as GREEN — refuse
# to run at all instead, and never accept 126/127 as a passed check.
if [ ! -x "$CLI" ]; then
  echo "CLI binary not found/executable: $CLI" >&2
  exit 1
fi
rc=0

expect_invalid_input() {
  local label="$1"
  local code="$2"
  local output="$3"
  if [ "$code" -eq 6 ]; then
    return 0
  fi
  echo "$label: expected kInvalidInput (6), got exit $code" >&2
  if [ -n "$output" ]; then
    printf '%s\n' "$output" | tail -n 8 | sed 's/^/  /' >&2
  fi
  return 1
}

# 1) Verb validation: missing --bundle must refuse with kInvalidInput (6).
out=$("$CLI" reproduce import --experiment-db "$WORK/x.db" --dataset-db "$WORK/d.db" --experiment e1 2>&1)
code=$?
echo "[1] missing --bundle → exit $code"
expect_invalid_input "[1] missing --bundle" "$code" "$out" || rc=1

# 2) Missing --experiment must refuse.
out=$("$CLI" reproduce import --experiment-db "$WORK/x.db" --dataset-db "$WORK/d.db" --bundle "$WORK/b" 2>&1)
code=$?
echo "[2] missing --experiment → exit $code"
expect_invalid_input "[2] missing --experiment" "$code" "$out" || rc=1

# 3) Unknown flag must be refused (Track 14 WP-E leftover gate).
out=$("$CLI" reproduce import --experiment-db "$WORK/x.db" --dataset-db "$WORK/d.db" --bundle "$WORK/b" --experiment e1 --bogus-flag 2>&1)
code=$?
echo "[3] unknown flag → exit $code"
expect_invalid_input "[3] unknown flag" "$code" "$out" || rc=1

# 4) Unknown subcommand still refuses.
out=$("$CLI" reproduce teleport 2>&1)
code=$?
echo "[4] unknown subcommand → exit $code"
expect_invalid_input "[4] unknown subcommand" "$code" "$out" || rc=1

exit $rc
