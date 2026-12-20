#!/usr/bin/env bash
# pi_p5_release_probe.sh — P5 release probe, Linux form.
#
# Linux twin of scripts/pi_p5_release_probe.ps1: release build -> staged ZIP ->
# out-of-repo relocation (spaces + Chinese) -> child PATH isolation -> cold
# start -> offscreen four-way NDVI delivery on the packaged runtimes with
# screenshots and a probe-report.json. Both forms share one report contract
# (schema sicnu.pi-p5-report/1, field set, step names, exit codes) locked by
# tests/test_pi_p5_probe_schema.cpp.
#
# Exit codes — identical semantics to the .ps1:
#   0 all acceptance rows passed; 1 probe infrastructure error;
#   2 acceptance item failed (report still complete); 3 host does not support
#   the probe (executed:false report written, nothing was executed).
#
# Platform boundary (by design, cmake/PiRuntime.cmake): bundling the Pi SDK /
# Node payload is Windows-only — SICNU_BUNDLE_PI refuses non-Windows hosts.
# The Linux package therefore carries the bundled CPython 3.12.16 runtime and
# the offline wheelhouse, while the delivery's Pi sections drive the REAL
# staged Pi product prefix (prepare_managed_env.sh layout) over the private
# sicnu.pi/1 protocol. The report verdict strings state this boundary
# explicitly; nothing pretends the Linux ZIP carries Node.
#
# Usage:
#   scripts/pi_p5_release_probe.sh [--language en|zh_CN] [--out-dir DIR]
#       [--prefix DIR] [--skip-build] [--build-dir DIR] [--test-build-dir DIR]
#       [--managed-root DIR]
set -uo pipefail

LANGUAGE='en'
OUT_DIR=''
PREFIX=''
SKIP_BUILD=0
BUILD_DIR=''
TEST_BUILD_DIR=''
MANAGED_ROOT=''

while [ $# -gt 0 ]; do
  case "$1" in
    --language)      LANGUAGE="$2"; shift 2 ;;
    --out-dir)       OUT_DIR="$2"; shift 2 ;;
    --prefix)        PREFIX="$2"; shift 2 ;;
    --skip-build)    SKIP_BUILD=1; shift ;;
    --build-dir)     BUILD_DIR="$2"; shift 2 ;;
    --test-build-dir) TEST_BUILD_DIR="$2"; shift 2 ;;
    --managed-root)  MANAGED_ROOT="$2"; shift 2 ;;
    *) echo "unknown arg: $1 (probe not executed)" >&2; exit 3 ;;
  esac
done
case "$LANGUAGE" in en|zh_CN) ;; *) echo "--language must be en or zh_CN" >&2; exit 3 ;; esac

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

# --------------------------------------------------------------- report ----
SCHEMA='sicnu.pi-p5-report/1'
TOOL_VERSION="$BASH_VERSION"
GENERATED_UTC="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
STATUS='running'
EXECUTED='true'
REASON=''
STEP_BUILD='null'
STEP_STAGING='null'
STEP_RELOCATION='null'
STEP_ISOLATION='null'
STEP_COLD_START='null'
STEP_DELIVERY='null'
PATH_ISOLATED='false'
SYSTEM_NODE_FOUND='true'
SYSTEM_NPM_FOUND='true'
SYSTEM_PYTHON_FOUND='true'
SCREENSHOTS_JSON='[]'
ROW_SDK='pending'
ROW_RELOCATION='pending'
ROW_RESULT='pending'
ROW_BILINGUAL='pending'

json_escape() {
  local s=$1
  s=${s//\\/\\\\}
  s=${s//\"/\\\"}
  printf '%s' "$s"
}

# The whole file is rewritten on every step (same discipline as the .ps1's
# Set-Step). Every key sits on its own line — tests/test_pi_p5_probe_schema
# parses this template statically.
write_report() {
  [ -n "$OUT_DIR" ] || return 0
  mkdir -p "$OUT_DIR"
  cat > "$OUT_DIR/probe-report.json" <<EOF
{
  "schema": "$SCHEMA",
  "generated_utc": "$(json_escape "$GENERATED_UTC")",
  "platform": "linux",
  "tool_version": "$(json_escape "$TOOL_VERSION")",
  "status": "$(json_escape "$STATUS")",
  "executed": $EXECUTED,
  "reason": "$(json_escape "$REASON")",
  "language": "$(json_escape "$LANGUAGE")",
  "steps": {
    "build": $STEP_BUILD,
    "staging": $STEP_STAGING,
    "relocation": $STEP_RELOCATION,
    "isolation": $STEP_ISOLATION,
    "cold_start": $STEP_COLD_START,
    "delivery": $STEP_DELIVERY
  },
  "path_isolated": $PATH_ISOLATED,
  "system_node_found": $SYSTEM_NODE_FOUND,
  "system_npm_found": $SYSTEM_NPM_FOUND,
  "system_python_found": $SYSTEM_PYTHON_FOUND,
  "screenshots": $SCREENSHOTS_JSON,
  "acceptance_rows": {
    "sdk_model_compatible": "$(json_escape "$ROW_SDK")",
    "offline_relocation": "$(json_escape "$ROW_RELOCATION")",
    "result_ui": "$(json_escape "$ROW_RESULT")",
    "bilingual": "$(json_escape "$ROW_BILINGUAL")"
  }
}
EOF
}

budget_exceeded() { # $1 = started seconds, $2 = budget minutes, $3 = label
  local elapsed=$(( SECONDS - $1 ))
  if [ "$elapsed" -gt $(( $2 * 60 )) ]; then
    REASON="$3 exceeded its $2 minute budget (took $(( elapsed / 60 )) min)"
    return 0
  fi
  return 1
}

fail_probe() { # infrastructure error path: report + exit 1
  STATUS='failed'
  [ -n "$REASON" ] || REASON=$1
  write_report
  echo "P5 probe infrastructure error: $REASON" >&2
  exit 1
}

# ----------------------------------------------------------- host guard ----
HOST_OS="$(uname -s)"
HOST_ARCH="$(uname -m)"
if [ "$HOST_OS" != "Linux" ] || [ "$HOST_ARCH" != "x86_64" ]; then
  EXECUTED='false'
  STATUS='not-executed'
  REASON='probe requires Linux x86_64 (release-package preset, bundled CPython, offscreen harness); no step was executed on this host'
  OUT_DIR="${OUT_DIR:-$REPO_ROOT/build-logs/pi-p5-not-executed}"
  write_report
  echo "P5 probe not executed on this host; report: $OUT_DIR/probe-report.json"
  exit 3
fi

SHORT_SHA="$(git -C "$REPO_ROOT" rev-parse --short HEAD 2>/dev/null || echo nogit)"
[ -n "$OUT_DIR" ] || OUT_DIR="$REPO_ROOT/build-logs/pi-p5-$(date +%Y%m%d)-$SHORT_SHA"
mkdir -p "$OUT_DIR"
[ -n "$BUILD_DIR" ] || BUILD_DIR="$REPO_ROOT/.build/release-package"
[ -n "$TEST_BUILD_DIR" ] || TEST_BUILD_DIR="$REPO_ROOT/.build/linux-dev"
[ -n "$MANAGED_ROOT" ] || MANAGED_ROOT="$REPO_ROOT/build-managed"
write_report

# ------------------------------------------------------------- build -------
BUILD_STARTED=$SECONDS
CACHE_FILE="$BUILD_DIR/CMakeCache.txt"
if [ "$SKIP_BUILD" -eq 1 ] && [ -f "$CACHE_FILE" ]; then
  STEP_BUILD="{\"mode\": \"reused\", \"build_dir\": \"$(json_escape "$BUILD_DIR")\", \"exit_code\": 0}"
else
  PYTHON_STAGE="$MANAGED_ROOT/python-runtime"
  if [ ! -d "$PYTHON_STAGE" ]; then
    REASON="prepared python runtime stage not found under $MANAGED_ROOT; run scripts/ci/prepare_managed_env.sh first"
    fail_probe "$REASON"
  fi
  echo 'Configuring release-package preset (single full release build of this track)...'
  # Packaging pins per docs/development/pi-product-agent/windows-packaging.md
  # (Release, ENABLE_TESTS=OFF, bundled CPython) plus the platform-agnostic
  # build-time choices recorded in the track DECISIONS: LTO off and Python
  # bindings skipped — the artifact is the install tree, not link-time
  # optimized binaries (same trade the CI platform lanes make).
  cmake --preset release-package \
    -DSICNU_PYTHON_RUNTIME_STAGE="$PYTHON_STAGE" \
    -DSICNU_EMBED_PYTHON=OFF \
    -DSICNU_LAB_SKIP_PYTHON_BINDINGS=ON \
    -DENABLE_LTO=OFF \
      > "$OUT_DIR/probe-build-configure.log" 2>&1 \
    || fail_probe "release-package configure failed; see $OUT_DIR/probe-build-configure.log"
  cmake --build "$BUILD_DIR" --target package -j2 \
    > "$OUT_DIR/probe-build.log" 2>&1 \
    || fail_probe "release-package build failed; see $OUT_DIR/probe-build.log"
  if budget_exceeded "$BUILD_STARTED" 90 'Release build'; then fail_probe "$REASON"; fi
  STEP_BUILD="{\"mode\": \"full\", \"build_dir\": \"$(json_escape "$BUILD_DIR")\", \"exit_code\": 0}"
fi
write_report

# ------------------------------------------------------------- staging -----
STAGING_STARTED=$SECONDS
if [ -n "$PREFIX" ]; then
  PKG_ROOT="$PREFIX"
else
  PKG_ROOT="$OUT_DIR-staging"
fi
if [ -e "$PKG_ROOT" ]; then
  fail_probe "staging prefix $PKG_ROOT already exists; the probe refuses overwrites"
fi
cmake --install "$BUILD_DIR" --prefix "$PKG_ROOT" \
  > "$OUT_DIR/probe-stage.log" 2>&1 \
  || fail_probe "cmake --install failed; see $OUT_DIR/probe-stage.log"
if budget_exceeded "$STAGING_STARTED" 60 'staging'; then fail_probe "$REASON"; fi
ZIP_PATH="$OUT_DIR/release-package.zip"
python3 - "$PKG_ROOT" "$ZIP_PATH" <<'PY'
import hashlib, sys, zipfile
from pathlib import Path
root, zip_path = Path(sys.argv[1]), Path(sys.argv[2])
digest = hashlib.sha256()
with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as archive:
    for path in sorted(root.rglob("*")):
        if path.is_file() and not path.is_symlink():
            name = str(path.relative_to(root))
            archive.write(path, name)
            with path.open("rb") as handle:
                for chunk in iter(lambda: handle.read(1 << 20), b""):
                    digest.update(chunk)
Path(zip_path + ".sha256").write_text(digest.hexdigest() + "\n", encoding="utf-8")
PY
[ -f "$ZIP_PATH" ] || fail_probe "expected release ZIP was not created at $ZIP_PATH"
ZIP_BYTES=$(wc -c < "$ZIP_PATH" | tr -d ' ')
STEP_STAGING="{\"exit_code\": 0, \"zip\": \"$(json_escape "$ZIP_PATH")\", \"sha256_sidecar\": true, \"zip_bytes\": $ZIP_BYTES}"
write_report

# ---------------------------------------------------------- relocation -----
RELOC_STARTED=$SECONDS
RELOC_ROOT="${TMPDIR:-/tmp}/pi p5 验收 迁移"
case "$RELOC_ROOT" in
  "${TMPDIR:-/tmp}"/*) rm -rf "$RELOC_ROOT" ;;
  *) fail_probe "refusing to relocate outside the temp root: $RELOC_ROOT" ;;
esac
mkdir -p "$RELOC_ROOT"
INSTALLED="$RELOC_ROOT/app"
python3 - "$ZIP_PATH" "$INSTALLED" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as archive:
    archive.extractall(sys.argv[2])
PY
if budget_exceeded "$RELOC_STARTED" 15 'relocation'; then fail_probe "$REASON"; fi
case "$RELOC_ROOT" in
  *" "*) ;; *) fail_probe "relocation path lost its space probe property: $RELOC_ROOT" ;;
esac
printf '%s' "$RELOC_ROOT" | grep -q '[^ -~]' || fail_probe "relocation path lost its Chinese probe property: $RELOC_ROOT"
STEP_RELOCATION="{\"exit_code\": 0, \"path\": \"$(json_escape "$RELOC_ROOT")\", \"space_and_cjk\": true}"
write_report

# ---------------------------------------------------------- isolation ------
# Minimal child PATH: the relocated install plus a tiny bin with a few
# non-runtime utilities. System node/npm/python must be unresolvable inside
# it — the package carries its own CPython, and the probe asks a plain `sh`
# WITH this exact environment, so the measurement covers the child, not the
# probe's own PATH.
TINY_BIN="$RELOC_ROOT/tinybin"
mkdir -p "$TINY_BIN"
for tool in env uname id sleep; do
  src="$(command -v "$tool" 2>/dev/null)" && ln -s "$src" "$TINY_BIN/$tool"
done
MINIMAL_PATH="$INSTALLED/bin:$TINY_BIN"
ISOLATION_TAG="$$"
PROBE_OUT="$RELOC_ROOT/where-$ISOLATION_TAG.txt"
env -i PATH="$MINIMAL_PATH" HOME="$RELOC_ROOT/home" /bin/sh -c \
  'for t in node npm python python3; do command -v "$t" 2>/dev/null || echo "MISSING:$t"; done' \
  > "$PROBE_OUT" 2>/dev/null
WHERE_HITS=$(grep -v '^MISSING:' "$PROBE_OUT" | sed '/^$/d' || true)
SYSTEM_NODE_FOUND='false'; SYSTEM_NPM_FOUND='false'; SYSTEM_PYTHON_FOUND='false'
while IFS= read -r hit; do
  [ -n "$hit" ] || continue
  case "$hit" in
    */node)     SYSTEM_NODE_FOUND='true' ;;
    */npm)      SYSTEM_NPM_FOUND='true' ;;
    */python*)  SYSTEM_PYTHON_FOUND='true' ;;
  esac
done <<EOF
$WHERE_HITS
EOF
rm -f "$PROBE_OUT"
PATH_ISOLATED='true'
[ "$SYSTEM_NODE_FOUND" = 'false' ] && [ "$SYSTEM_NPM_FOUND" = 'false' ] && [ "$SYSTEM_PYTHON_FOUND" = 'false' ] || PATH_ISOLATED='false'
STEP_ISOLATION="{\"child_path\": \"$(json_escape "$MINIMAL_PATH")\", \"system_node_found\": $SYSTEM_NODE_FOUND, \"system_npm_found\": $SYSTEM_NPM_FOUND, \"system_python_found\": $SYSTEM_PYTHON_FOUND}"
write_report

# --------------------------------------------------------- cold start ------
COLD_STARTED=$SECONDS
APP_EXE="$INSTALLED/bin/sicnu_geo_rs"
[ -x "$APP_EXE" ] || fail_probe "packaged app binary not found at $APP_EXE (install contract)"
env -i PATH="$MINIMAL_PATH" HOME="$RELOC_ROOT/home" QT_QPA_PLATFORM=offscreen \
  "$APP_EXE" > /dev/null 2>&1 &
COLD_PID=$!
sleep 30
if kill -0 "$COLD_PID" 2>/dev/null; then
  COLD_OK=1
  kill "$COLD_PID" 2>/dev/null
  wait "$COLD_PID" 2>/dev/null
else
  COLD_OK=0
fi
if budget_exceeded "$COLD_STARTED" 2 'cold start probe'; then fail_probe "$REASON"; fi
[ "$COLD_OK" -eq 1 ] || fail_probe "packaged app exited during cold start"
STEP_COLD_START="{\"exit_code\": 0, \"exe\": \"$(json_escape "$APP_EXE")\", \"seconds\": 30}"
write_report

# ----------------------------------------------------------- delivery ------
# Four-way harness (en/zh x Native/Pi) with the packaged CPython as the
# managed bootstrap and the REAL staged Pi product prefix for the Pi sections
# (the Linux ZIP carries no Node payload by design — see the header). The
# harness binary itself is dev-side tooling from --test-build-dir. The managed
# environment root is prepared first (python:environment action=prepare),
# exactly as an installed app would on first run.
DELIVERY_STARTED=$SECONDS
PACKAGE_PYTHON="$(find "$INSTALLED/libexec/sicnu-geo-rs/python" -type f -name python3 -path '*/bin/*' | head -1)"
[ -n "$PACKAGE_PYTHON" ] || fail_probe "packaged bundled python3 not found under libexec/sicnu-geo-rs/python"
HARNESS_EXE="$TEST_BUILD_DIR/tests/test_python_agent_gui_delivery"
# test_python_agent_mvp sets RUNTIME_OUTPUT_DIRECTORY to the build root
# (#2106) so CI can execute it directly; it is not under tests/.
PREPARE_EXE="$TEST_BUILD_DIR/test_python_agent_mvp"
[ -x "$HARNESS_EXE" ] || fail_probe "four-way harness binary not found at $HARNESS_EXE; build --test-build-dir (tests-enabled) first"
[ -x "$PREPARE_EXE" ] || fail_probe "managed-environment prepare harness not found at $PREPARE_EXE"

MANAGED_ENV="$RELOC_ROOT/managed-env"
mkdir -p "$MANAGED_ENV"
SCRUBBED_TAIL() { # raw console -> scrubbed tail (same redaction set as the .ps1)
  sed -E 's/sk-[A-Za-z0-9_-]+/[redacted]/g; s/[A-Za-z0-9_]*_API_?KEY/[redacted]/g; s/[A-Za-z0-9_]*_BASE_?URL/[redacted]/g; s/[A-Za-z0-9_]*_PI_P4_[A-Z_]*/[redacted]/g' \
    "$1" 2>/dev/null | tail -c 4000 > "$2" || true
}

DELIVERY_ENV=(
  "PATH=$MINIMAL_PATH"
  'QT_QPA_PLATFORM=offscreen'
  "HOME=$RELOC_ROOT/home"
  "SICNU_TEST_PYTHON_ENV_ROOT=$MANAGED_ENV"
  "SICNU_PYTHON_EXECUTABLE=$PACKAGE_PYTHON"
  'SICNU_PYTHON_EXECUTION=trusted_local'
)
echo 'Preparing the relocated managed Python environment (python:environment action=prepare)...'
PREPARE_STARTED=$SECONDS
RAW_PREPARE="$RELOC_ROOT/prepare-raw-$ISOLATION_TAG.log"
env -i "${DELIVERY_ENV[@]}" "$PREPARE_EXE" \
  'Python agent prepares an environment and delivers a verified NDVI change mask' \
  > "$RAW_PREPARE" 2>&1
PREPARE_RC=$?
if budget_exceeded "$PREPARE_STARTED" 15 'managed-env prepare'; then fail_probe "$REASON"; fi
SCRUBBED_TAIL "$RAW_PREPARE" "$OUT_DIR/delivery-prepare-console-scrubbed.log"
rm -f "$RAW_PREPARE"
if [ "$PREPARE_RC" -ne 0 ]; then
  STEP_DELIVERY="{\"rows\": [], \"exit_code\": 2, \"failed_step\": \"managed-env prepare\", \"prepare_exit_code\": $PREPARE_RC}"
  DELIVERY_OK=0
else
  LANG_OUT="$OUT_DIR/delivery-fourway"
  mkdir -p "$LANG_OUT"
  # Real staged Pi prefix, merged single-prefix install view (PiRuntime +
  # PiProduct components), assembled from the prepared managed stages.
  PI_PREFIX="$RELOC_ROOT/pi-install"
  NODE_BIN="$MANAGED_ROOT/pi-sdk/libexec/sicnu-geo-rs/node/node"
  NODE_MODULES="$MANAGED_ROOT/pi-sdk/libexec/sicnu-geo-rs/pi-agent/node_modules"
  if [ ! -x "$NODE_BIN" ] || [ ! -d "$NODE_MODULES" ] \
     || [ ! -f "$MANAGED_ROOT/pi-sdk/share/sicnu-geo-rs/pi-runtime.json" ] \
     || [ ! -f "$MANAGED_ROOT/pi-product/share/sicnu-geo-rs/pi-product.json" ]; then
    STEP_DELIVERY='{"rows": [], "exit_code": 2, "failed_step": "staged Pi stages incomplete"}'
    DELIVERY_OK=0
  else
    mkdir -p "$PI_PREFIX/share/sicnu-geo-rs" "$PI_PREFIX/libexec/sicnu-geo-rs"
    # Full payload copies: pi_process verify() walks the three SDK roots and
    # refuses symlinks (noLink), so the staged stages must land as real bytes
    # (receipt hashes cover content, not directory entries).
    cp "$MANAGED_ROOT/pi-sdk/share/sicnu-geo-rs/pi-runtime.json" "$PI_PREFIX/share/sicnu-geo-rs/"
    cp "$MANAGED_ROOT/pi-product/share/sicnu-geo-rs/pi-product.json" "$PI_PREFIX/share/sicnu-geo-rs/"
    cp -R "$MANAGED_ROOT/pi-sdk/libexec/sicnu-geo-rs/node" "$PI_PREFIX/libexec/sicnu-geo-rs/"
    cp -R "$MANAGED_ROOT/pi-sdk/libexec/sicnu-geo-rs/pi-agent" "$PI_PREFIX/libexec/sicnu-geo-rs/"
    cp -R "$MANAGED_ROOT/pi-sdk/share/sicnu-geo-rs/pi" "$PI_PREFIX/share/sicnu-geo-rs/"
    cp -R "$MANAGED_ROOT/pi-product/libexec/sicnu-geo-rs/pi-product" "$PI_PREFIX/libexec/sicnu-geo-rs/"
    RAW_CONSOLE="$RELOC_ROOT/delivery-raw-$ISOLATION_TAG.log"
    env -i "${DELIVERY_ENV[@]}" \
      "SICNU_TEST_PI_PRODUCT_PREFIX=$PI_PREFIX" \
      "SICNU_PI_P4_SCREENSHOT_DIR=$LANG_OUT" \
      "$HARNESS_EXE" \
      'Approved Python GUI calls deliver the raster, lineage and terminal task row' \
      > "$RAW_CONSOLE" 2>&1
    DELIVERY_RC=$?
    if budget_exceeded "$DELIVERY_STARTED" 15 'offscreen delivery'; then fail_probe "$REASON"; fi
    SCRUBBED_TAIL "$RAW_CONSOLE" "$LANG_OUT/console-scrubbed.log"
    rm -f "$RAW_CONSOLE"
    DELIVERY_OK=1
    [ "$DELIVERY_RC" -eq 0 ] || DELIVERY_OK=0
    SCREENSHOTS_JSON="$(
      python3 - "$LANG_OUT" <<'PY'
import json, sys
from pathlib import Path
paths = sorted(str(path) for path in Path(sys.argv[1]).glob("*.png"))
print(json.dumps(paths))
PY
    )"
    STEP_DELIVERY="{\"harness\": \"Approved Python GUI calls deliver the raster, lineage and terminal task row\", \"exit_code\": $DELIVERY_RC, \"packaged_python\": \"$(json_escape "$PACKAGE_PYTHON")\", \"staged_pi_prefix\": \"$(json_escape "$PI_PREFIX")\"}"
  fi
fi
write_report

# ---------------------------------------------------- acceptance rows ------
if [ "$DELIVERY_OK" -eq 1 ]; then
  ROW_SDK='passed (packaged CPython runtime + real sicnu.pi/1 protocol via the staged Pi 1.10.0 prefix + loopback model fixture; Pi payload bundling is Windows-only by cmake/PiRuntime.cmake; real StepFun tracked separately as P4-REAL)'
  ROW_RESULT='passed (result card assetId, show-on-map action, GDAL 4x3 mask oracle 9 valid/4 changed/NoData 255)'
  ROW_BILINGUAL='passed (en + zh_CN within the four-way harness, applied-language checks)'
else
  ROW_SDK='failed'
  ROW_RESULT='failed'
  ROW_BILINGUAL='failed'
fi
if [ "$PATH_ISOLATED" = 'true' ] && [ "$DELIVERY_OK" -eq 1 ]; then
  ROW_RELOCATION='passed (relocated ZIP, minimal child PATH with no system node/npm/python, packaged CPython + wheelhouse)'
else
  ROW_RELOCATION='failed'
fi
STATUS='passed'
for row in "$ROW_SDK" "$ROW_RELOCATION" "$ROW_RESULT" "$ROW_BILINGUAL"; do
  if [ "$row" = 'failed' ]; then STATUS='failed'; fi
done
write_report
echo "P5 probe finished: $STATUS (report: $OUT_DIR/probe-report.json)"
if [ "$STATUS" = 'failed' ]; then
  exit 2
fi
exit 0
