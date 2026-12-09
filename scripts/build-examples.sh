#!/usr/bin/env bash
# scripts/build-examples.sh — out-of-tree SDK consumer validation.
#
# 1. installs the exp-rs SDK into a scratch prefix (DESTDIR-free, controlled)
# 2. configures + builds every example plugin against ONLY that prefix
# 3. runs `plugin validate` on each example package
#
# Usage: scripts/build-examples.sh [build-dir] [install-prefix]
# Both default under /tmp so the repo tree stays clean.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${1:-/tmp/exprs-sdk-check/build}"
PREFIX="${2:-/tmp/exprs-sdk-check/prefix}"
PARALLEL="${EXP_RS_EXAMPLE_PARALLEL:-2}"

REPO_BUILD_DIR="${REPO_BUILD:-${REPO_ROOT}/build}"

echo "== installing ExpRS SDK into ${PREFIX}"
cmake --install "${REPO_BUILD_DIR}" --prefix "${PREFIX}" >/dev/null

EXAMPLES=(
  cpp-operator-demo
  agent-tool-demo
  data-provider-demo
  model-runtime-demo
  ui-dock-demo
)

for example in "${EXAMPLES[@]}"; do
  echo "== building example: ${example}"
  cmake -S "${REPO_ROOT}/examples/plugins/${example}" \
        -B "${BUILD_DIR}/${example}" \
        -DCMAKE_PREFIX_PATH="${PREFIX}" \
        -DCMAKE_BUILD_TYPE=Release >/dev/null
  cmake --build "${BUILD_DIR}/${example}" --parallel "${PARALLEL}" >/dev/null
done

echo "== validating example manifests"
CLI="${PREFIX}/bin/sicnu_geo_rs_cli"
if [ ! -x "${CLI}" ]; then
  for candidate in \
      "${REPO_BUILD_DIR}/bin/sicnu_geo_rs_cli" \
      "${REPO_BUILD_DIR}/sicnu_geo_rs_cli"; do
    if [ -x "${candidate}" ]; then
      CLI="${candidate}"
      break
    fi
  done
fi
if [ ! -x "${CLI}" ]; then
  echo "build-examples: sicnu_geo_rs_cli not found in ${PREFIX}/bin or ${REPO_BUILD_DIR}" >&2
  exit 1
fi

for example in "${EXAMPLES[@]}"; do
  echo "== validating example manifest: ${example}"
  SICNU_PLUGIN_PATH="${REPO_ROOT}/examples/plugins" "${CLI}" plugin validate \
    "${REPO_ROOT}/examples/plugins/${example}" --json
done

echo "== all examples built and validated against the installed SDK"
