#!/usr/bin/env bash
# tests/test_local_gate_semantics.sh — exit-code semantics self-test for
# scripts/local-gate.sh (GOAL local-gate-green-202612 WP A).
#
# Locks the four contract paths the completion gate names, without building
# anything (sandboxed copies + --skip isolation; the only real-repo runs are
# ctest -N registry queries and an lupdate-less checker invocation):
#
#   1. pass            -> exit 0
#   2. failure         -> exit non-zero
#   3. tool missing    -> exit 0, output contains not-executed;
#                         with --strict       -> exit non-zero
#   4. empty selection -> exit non-zero (a -R regex matching nothing fails)
#
#   5. node step accounting: a prerequisite-unmet lifecycle run is reported
#      as skipped and does NOT fail the step; an asserting lifecycle run does.
#
#   6. L3 build-step derivation (landing-verify-uncompiled-merges-202701):
#      a missing/failing affected_targets derivation FAILS the build step —
#      never a silent fallback to the consumer list (#3050/#3051 hole);
#      a succeeding derivation feeds its stdout to cmake --build --target.
#
# Exit codes: 0 = all checks passed, 1 = at least one check failed.
set -u

# The gate's real operating environment is a plain shell. ctest's harness
# pins PYTHONHOME to the managed CPython prefix (CTestCustom.cmake), which
# breaks a distro `python3` of a different version — strip that pin from
# every gate invocation here so the test exercises the gate, not the pin.
run_gate() { env -u PYTHONHOME -u PYTHONPATH bash "$@"; }

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REAL_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
GATE="$REAL_ROOT/scripts/local-gate.sh"

PASS=0
FAIL=0
ok()   { PASS=$((PASS+1)); printf 'ok   %s\n' "$1"; }
bad()  { FAIL=$((FAIL+1)); printf 'BAD  %s\n' "$1"; }

check_exit() { # name expected expected_mode actual
  local name="$1" expected="$2" mode="$3" actual="$4" verdict=no
  if [ "$mode" = "eq" ] && [ "$actual" -eq "$expected" ]; then verdict=yes
  elif [ "$mode" = "ne" ] && [ "$actual" -ne "$expected" ]; then verdict=yes
  fi
  if [ "$verdict" = yes ]; then ok "$name (exit=$actual)"; else bad "$name (expected $mode $expected, got exit=$actual)"; fi
}

SBX="$(mktemp -d "${TMPDIR:-/tmp}/lgg-semantics-XXXXXXXX")"
trap 'rm -rf "$SBX"' EXIT

# ── sandbox skeleton: gate copy + planning dir for the words step ──────────
mkdir -p "$SBX/scripts" "$SBX/.planning/run-history-cross-project-and-bridge-sync-202612"
cp "$GATE" "$SBX/scripts/local-gate.sh"
: > "$SBX/.planning/run-history-cross-project-and-bridge-sync-202612/clean.md"

# The github step fail-closes when origin/master cannot be resolved (#2975,
# since #2990): give the sandbox its own tiny git history whose origin/master
# ref points at its HEAD, so the zero-diff assertion has something true to
# compare. Hook and signing isolation keeps the fixture independent of host
# git configuration (a global commit.gpgsign would otherwise fail the commit).
mkdir -p "$SBX/.githooks"
git -C "$SBX" init -q -b master
git -C "$SBX" -c core.hooksPath="$SBX/.githooks" -c commit.gpgsign=false \
    -c user.email=gate-fixture@example.invalid -c user.name="gate fixture" add -A
git -C "$SBX" -c core.hooksPath="$SBX/.githooks" -c commit.gpgsign=false \
    -c user.email=gate-fixture@example.invalid -c user.name="gate fixture" \
    commit -qm "sandbox baseline"
git -C "$SBX" update-ref refs/remotes/origin/master HEAD
FULL_PATH="$(command -v node | sed "s|/node$||"):/usr/bin:/bin"
STRIPPED_PATH="/usr/bin:/bin"

# ═ 1. pass path: only words + github execute; both green → exit 0 ══════════
OUT=$( cd "$SBX" && run_gate scripts/local-gate.sh --fast \
      --skip configure,build,ctest,node,translations 2>&1 )
RC=$?
check_exit "pass path exits 0" 0 eq "$RC"
printf '%s\n' "$OUT" | grep -q "words: PASS" \
  && ok "pass path: words PASS" || bad "pass path: words not PASS"
printf '%s\n' "$OUT" | grep -q "github: PASS" \
  && ok "pass path: github PASS" || bad "pass path: github not PASS"

# ═ 2. failure path: words hit → exit 1 ════════════════════════════════════
printf '尽量 hit fixture\n' > "$SBX/.planning/run-history-cross-project-and-bridge-sync-202612/dirty.md"
OUT=$( cd "$SBX" && run_gate scripts/local-gate.sh --fast \
      --skip configure,build,ctest,node,translations 2>&1 )
RC=$?
check_exit "failure path exits non-zero" 0 ne "$RC"
printf '%s\n' "$OUT" | grep -q "words: FAIL" \
  && ok "failure path: words FAIL" || bad "failure path: words not FAIL"
rm "$SBX/.planning/run-history-cross-project-and-bridge-sync-202612/dirty.md"

# ═ 3. tool-missing path: no node, no python3 → not-executed, exit 0 ═══════
OUT=$( cd "$SBX" && env -u PYTHONHOME -u PYTHONPATH PATH="$STRIPPED_PATH" bash scripts/local-gate.sh --fast \
      --skip configure,build,ctest,words,github 2>&1 )
RC=$?
check_exit "tool-missing path exits 0" 0 eq "$RC"
printf '%s\n' "$OUT" | grep -q "not-executed" \
  && ok "tool-missing path reports not-executed" || bad "tool-missing path: no not-executed line"

# ═ 3b. --strict turns the same not-executed into a failure ════════════════
OUT=$( cd "$SBX" && env -u PYTHONHOME -u PYTHONPATH PATH="$STRIPPED_PATH" bash scripts/local-gate.sh --fast --strict \
      --skip configure,build,ctest,words,github 2>&1 )
RC=$?
check_exit "--strict exits 1 on not-executed" 1 eq "$RC"

# ═ 3c. translations: checker environment error (exit 2) → not-executed ════
# The checker's documented environment error is manufactured with the
# "broken $LUPDATE wrapper" case its own run_lupdate callout names (#2179):
# an executable that fails without writing the output .ts -> RuntimeError ->
# exit 2. (A nonexistent $LUPDATE path maps to the same exit 2 since the
# checker gained an existence check; the wrapper stays to cover the
# run-time failure path.)
cat > "$SBX/broken-lupdate" <<'LUFIX'
#!/bin/sh
echo "broken wrapper" >&2
exit 3
LUFIX
chmod +x "$SBX/broken-lupdate"
OUT=$( LUPDATE="$SBX/broken-lupdate" run_gate "$GATE" --fast \
      --skip configure,build,ctest,node,words,github 2>&1 )
RC=$?
check_exit "translations broken-lupdate exits 0" 0 eq "$RC"
printf '%s\n' "$OUT" | grep -q "translations: not-executed" \
  && ok "translations broken-lupdate reports not-executed" || bad "translations broken-lupdate not reported"
OUT=$( LUPDATE="$SBX/broken-lupdate" run_gate "$GATE" --fast --strict \
      --skip configure,build,ctest,node,words,github 2>&1 )
RC=$?
check_exit "--strict exits 1 on translations not-executed" 1 eq "$RC"

# ═ 4. empty selection path: -R regex matching nothing → exit non-zero ═════
# Real repo (build dir configured): ctest -N is a registry query, no builds.
OUT=$( QT_QPA_PLATFORM=offscreen run_gate "$GATE" --fast \
      --skip configure,build,node,translations,words,github \
      --tests "test_local_gate_semantics_NO_SUCH_FAMILY" 2>&1 )
RC=$?
check_exit "empty selection exits non-zero" 0 ne "$RC"
printf '%s\n' "$OUT" | grep -q "空选择" \
  && ok "empty selection reported as 空选择" || bad "empty selection not reported"

# ═ 5. node step accounting: skip vs fail for the lifecycle test ═══════════
mkdir -p "$SBX/pi/test" "$SBX/pi/product-runtime/test"
cat > "$SBX/pi/test/main-suite.test.mjs" <<'EOF'
import test from "node:test";
test("main suite fixture passes", () => { });
EOF
# 5a. lifecycle skips on unmet prerequisite (mirrors the shipped test's
#     contract: marker line + t.skip, exit 0)
cat > "$SBX/pi/product-runtime/test/model-runtime-lifecycle.test.mjs" <<'EOF'
import path from "node:path";
import test from "node:test";
test("lifecycle fixture", async (t) => {
  const v = process.env.SICNU_TEST_PI_NODE_MODULES;
  if (!v || !path.isAbsolute(v)) {
    console.log("# SKIP reason=prerequisite-unmet var=SICNU_TEST_PI_NODE_MODULES");
    t.skip("prerequisite SICNU_TEST_PI_NODE_MODULES unmet");
    return;
  }
});
EOF
OUT=$( cd "$SBX" && PATH="$FULL_PATH" bash scripts/local-gate.sh --fast \
      --skip configure,build,ctest,translations,words,github 2>&1 )
RC=$?
check_exit "lifecycle skip keeps node green" 0 eq "$RC"
printf '%s\n' "$OUT" | grep -q "model-runtime-lifecycle: skipped" \
  && ok "lifecycle skip reported as skipped" || bad "lifecycle skip not reported as skipped"

# 5c. lifecycle test file missing -> node-lifecycle NOT-EXECUTED (strict-countable)
rm -f "$SBX/pi/product-runtime/test/model-runtime-lifecycle.test.mjs"
OUT=$( cd "$SBX" && PATH="$FULL_PATH" bash scripts/local-gate.sh --fast \
      --skip configure,build,ctest,translations,words,github 2>&1 )
RC=$?
check_exit "lifecycle file missing keeps gate green" 0 eq "$RC"
printf '%s\n' "$OUT" | grep -q "node-lifecycle.*NOT-EXECUTED" \
  && ok "lifecycle file missing registers node-lifecycle not-executed" || bad "lifecycle file missing not registered"
OUT=$( cd "$SBX" && PATH="$FULL_PATH" bash scripts/local-gate.sh --fast --strict \
      --skip configure,build,ctest,translations,words,github 2>&1 )
RC=$?
check_exit "--strict exits 1 on lifecycle file missing" 1 eq "$RC"

# 5b. lifecycle failure still fails the step
cat > "$SBX/pi/product-runtime/test/model-runtime-lifecycle.test.mjs" <<'EOF'
import test from "node:test";
test("lifecycle fixture fails", () => { process.exitCode = 1; });
EOF
OUT=$( cd "$SBX" && PATH="$FULL_PATH" bash scripts/local-gate.sh --fast \
      --skip configure,build,ctest,translations,words,github 2>&1 )
RC=$?
check_exit "lifecycle failure fails node step" 0 ne "$RC"
printf '%s\n' "$OUT" | grep -q "model-runtime-lifecycle: FAIL" \
  && ok "lifecycle failure reported as FAIL" || bad "lifecycle failure not reported as FAIL"

# ═ 6. L3 build-step derivation: fail-closed, wiring, reason passthrough ═══
# 6a. derivation script MISSING -> build step FAIL with the reason, no
#     fallback to the default consumer list, gate exit non-zero. (The
#     sandbox has no scripts/dev/ — exactly the pre-L3 shape that let
#     uncompiled merges through with the hardcoded list.)
OUT=$( cd "$SBX" && run_gate scripts/local-gate.sh --fast \
      --skip configure,ctest,node,translations,words,github 2>&1 )
RC=$?
check_exit "derivation missing exits non-zero" 0 ne "$RC"
printf '%s\n' "$OUT" | grep -q "affected-target derivation failed" \
  && ok "derivation missing: build step FAIL" || bad "derivation missing: no FAIL line"
printf '%s\n' "$OUT" | grep -q "affected targets (derived):" \
  && bad "derivation missing: fell back to a derived list" || ok "derivation missing: no fallback list"

# 6b. succeeding derivation feeds stdout to the build step: the note shows
#     the derived names and the (sandbox-fatal) cmake call gets them as
#     --target arguments. cmake itself fails in the sandbox (no configured
#     tree) — that failure is expected and must NOT look like a derivation
#     failure.
mkdir -p "$SBX/scripts/dev"
cat > "$SBX/scripts/dev/affected_targets.py" <<'PYFIX'
#!/usr/bin/env python3
import sys
print("fake_target_a fake_target_b")
PYFIX
OUT=$( cd "$SBX" && run_gate scripts/local-gate.sh --fast \
      --skip configure,ctest,node,translations,words,github 2>&1 )
RC=$?
check_exit "derivation ok path still fails on sandbox cmake" 0 ne "$RC"
printf '%s\n' "$OUT" | grep -q "affected targets (derived): fake_target_a fake_target_b" \
  && ok "derivation ok: derived names reach the build step" || bad "derivation ok: names not wired"
printf '%s\n' "$OUT" | grep -q "affected-target derivation failed" \
  && bad "derivation ok: misreported as derivation failure" || ok "derivation ok: no false derivation failure"

# 6c. a failing derivation (exit 3 + reason) FAILS the build step and the
#     reason surfaces verbatim — no silent fallback.
cat > "$SBX/scripts/dev/affected_targets.py" <<'PYFIX'
#!/usr/bin/env python3
import sys
print("affected-targets: ERROR: compile_commands.json not found (build tree configured?)", file=sys.stderr)
sys.exit(3)
PYFIX
OUT=$( cd "$SBX" && run_gate scripts/local-gate.sh --fast \
      --skip configure,ctest,node,translations,words,github 2>&1 )
RC=$?
check_exit "derivation error exits non-zero" 0 ne "$RC"
printf '%s\n' "$OUT" | grep -q "affected-target derivation failed (exit 3)" \
  && ok "derivation error: exit code surfaced" || bad "derivation error: exit code missing"
printf '%s\n' "$OUT" | grep -q "compile_commands.json not found" \
  && ok "derivation error: reason passed through" || bad "derivation error: reason missing"

# ═ summary ════════════════════════════════════════════════════════════════
printf '%s\n' "────────────────────────────────"
printf 'semantics self-test: %d passed, %d failed\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ] || exit 1
exit 0
