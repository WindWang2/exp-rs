#!/usr/bin/env bash
# run_test_tier.sh — bounded platform test lane driver, POSIX/Linux twin of
# run_test_tier.ps1 (#1682, goal-01 R1). Builds ONLY the tier=platform test
# targets and runs `ctest -L tier=platform` serially. -j2 is the repo-wide
# build cap (#GOAL Build resources); ctest runs -j1 per #1751/#2234.
#
# Usage:
#   scripts/ci/run_test_tier.sh --build-dir .build/linux-dev [--targets "a b c"] [--list]
set -euo pipefail

BUILD_DIR=""
TARGETS="test_platform_portability test_portability_source_contract test_plugin_host_process test_workflow_run_lock_r4 test_agent_ops_ui_smoke test_cli_batch_manifest"
LIST=0
while [ $# -gt 0 ]; do
  case "$1" in
    --build-dir) BUILD_DIR="$2"; shift 2 ;;
    --targets)   TARGETS="$2"; shift 2 ;;
    --list)      LIST=1; shift ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

if [ "$LIST" = "1" ]; then
  echo "tier=platform targets (default):"
  for t in $TARGETS; do echo "  $t"; done
  exit 0
fi

[ -n "$BUILD_DIR" ] || { echo "--build-dir required" >&2; exit 2; }
[ -d "$BUILD_DIR" ] || { echo "build dir not found: $BUILD_DIR" >&2; exit 2; }

# 1. Validate targets exist (ninja: build.ninja rule heads; make: cmake help).
NINJA_FILE="$BUILD_DIR/build.ninja"
if [ -f "$NINJA_FILE" ]; then
  for t in $TARGETS; do
    if ! grep -qE "^build ${t}( |:)" "$NINJA_FILE"; then
      echo "target '$t' not in build tree $BUILD_DIR (platform-guarded or typo?)" >&2
      exit 3
    fi
  done
fi

# 2. Bounded build (-j2 hard cap).
export QT_QPA_PLATFORM=offscreen
CMAKE_BUILD_PARALLEL_LEVEL=2
echo ">> cmake --build $BUILD_DIR --parallel 2 --target $TARGETS"
cmake --build "$BUILD_DIR" --parallel 2 --target $TARGETS

# 3. Labeled serial run (#GOAL Tests: ctest -j1, 600 s ceiling per case).
echo ">> ctest --test-dir $BUILD_DIR -L tier=platform -j1 --timeout 600 --output-on-failure"
ctest --test-dir "$BUILD_DIR" -L tier=platform -j 1 --timeout 600 --output-on-failure
echo "tier=platform lane: 100% passed"
