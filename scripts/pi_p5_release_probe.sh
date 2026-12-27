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
#   2 acceptance item failed or partial (report still complete); 3 host does not support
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
STEP_VISIBLE_ROWS='null'
STEP_ERROR='null'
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
    "delivery": $STEP_DELIVERY,
    "visible_rows": $STEP_VISIBLE_ROWS,
    "error": $STEP_ERROR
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

compute_build_budget() { # host load/free memory -> bounded adaptive release-build budget
  local cpu_count load1 mem_available_mb
  cpu_count="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)"
  load1="$(awk '{print $1}' /proc/loadavg 2>/dev/null || echo 0)"
  mem_available_mb="$(awk '/MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo 2>/dev/null || echo 0)"
  python3 - "$cpu_count" "$load1" "$mem_available_mb" <<'BUDGET_PY'
import math, sys
cpu_count = max(1, int(sys.argv[1]))
load1 = float(sys.argv[2])
mem_available_mb = max(0, int(sys.argv[3]))
# The dominant constraint extends the 90-minute base budget: +60 min when
# load1 is twice the CPU count, or when less than about 1 GiB is available
# against a 16 GiB comfort floor. The total stays hard-capped at 150 minutes.
load_extension = min(60, math.ceil(max(0.0, load1 / cpu_count - 1.0) * 60.0))
memory_extension = min(60, math.ceil(max(0, 16384 - mem_available_mb) / 1024.0 * 4.0))
extension = max(load_extension, memory_extension)
budget = min(150, 90 + extension)
print(f"BUILD_HOST_CPU_COUNT={cpu_count}")
print(f"BUILD_HOST_LOAD1={load1:.2f}")
print(f"BUILD_HOST_MEM_AVAILABLE_MB={mem_available_mb}")
print(f"BUILD_BUDGET_EXTENSION_MINUTES={extension}")
print(f"BUILD_BUDGET_MINUTES={budget}")
BUDGET_PY
}

deidentify() { # stdin -> stdout with user-directory paths replaced (evidence logs/report fields)
  sed -e "s|$REPO_ROOT|<repo>|g" -e 's|/home/[^/"[:space:]]*|<home>|g'
}

fail_probe() { # infrastructure error path: report + exit 1
  STATUS='failed'
  [ -n "$REASON" ] || REASON=$1
  STEP_ERROR="{\"message\": \"$(json_escape "$REASON")\", \"exit_code\": 1}"
  # Fail closed for the no-model-text evidence policy: screenshots are
  # published only from the sanitized staging directory, never recursively
  # deleted from an arbitrary --out-dir.
  SCREENSHOTS_JSON='[]'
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
BUILD_DIR_REPORT="$(printf '%s' "$BUILD_DIR" | deidentify)" # the report carries no user-directory paths
write_report

# ------------------------------------------------------------- build -------
BUILD_STARTED=$SECONDS
if ! command -v python3 >/dev/null 2>&1; then
  fail_probe 'python3 is required to compute and enforce the host-adaptive release-build budget'
fi
eval "$(compute_build_budget)"
CACHE_FILE="$BUILD_DIR/CMakeCache.txt"
if [ "$SKIP_BUILD" -eq 1 ] && [ -f "$CACHE_FILE" ]; then
  STEP_BUILD="{\"mode\": \"reused\", \"build_dir\": \"$(json_escape "$BUILD_DIR_REPORT")\", \"budget_minutes\": $BUILD_BUDGET_MINUTES, \"budget_base_minutes\": 90, \"budget_extension_minutes\": $BUILD_BUDGET_EXTENSION_MINUTES, \"host_load1\": $BUILD_HOST_LOAD1, \"host_cpu_count\": $BUILD_HOST_CPU_COUNT, \"host_mem_available_mb\": $BUILD_HOST_MEM_AVAILABLE_MB, \"exit_code\": 0}"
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
      2>&1 | deidentify > "$OUT_DIR/probe-build-configure.log" \
    || fail_probe "release-package configure failed; see $OUT_DIR/probe-build-configure.log"
  # The adaptive budget is an enforcement boundary, not a post-hoc note:
  # the Python driver puts cmake/ninja in their own process group, streams a
  # deidentified log, and SIGTERM/SIGKILLs the whole group at the deadline.
  python3 - "$BUILD_BUDGET_MINUTES" "$BUILD_DIR" "$OUT_DIR/probe-build.log" "$REPO_ROOT" <<'BUDGETED_BUILD_PY'
import os
import re
import signal
import subprocess
import sys
import threading

budget_minutes = int(sys.argv[1])
build_dir = sys.argv[2]
log_path = sys.argv[3]
repo_root = sys.argv[4]
timeout_s = budget_minutes * 60
timed_out = threading.Event()

proc = subprocess.Popen(
    ["cmake", "--build", build_dir, "--target", "package", "-j2"],
    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True)

def enforce_budget():
    try:
        proc.wait(timeout=timeout_s)
        return
    except subprocess.TimeoutExpired:
        timed_out.set()
    for sig, grace in ((signal.SIGTERM, 30), (signal.SIGKILL, 0)):
        try:
            os.killpg(proc.pid, sig)
        except ProcessLookupError:
            return
        if not grace:
            return
        try:
            proc.wait(timeout=grace)
            return
        except subprocess.TimeoutExpired:
            pass

threading.Thread(target=enforce_budget, daemon=True).start()
with open(log_path, "w", encoding="utf-8", errors="replace") as log:
    for raw in proc.stdout:
        line = raw.decode("utf-8", "replace")
        line = line.replace(repo_root, "<repo>")
        line = re.sub(r"/home/[^/\s\"]+", "<home>", line)
        log.write(line)
    if timed_out.is_set():
        log.write(f"[probe] release build exceeded its {budget_minutes} minute budget; process group terminated\n")
return_code = proc.wait()
sys.exit(124 if timed_out.is_set() else return_code)
BUDGETED_BUILD_PY
  BUILD_RC=$?
  if [ "$BUILD_RC" -eq 124 ]; then
    fail_probe "Release build exceeded its host-adaptive $BUILD_BUDGET_MINUTES minute budget; see $OUT_DIR/probe-build.log"
  elif [ "$BUILD_RC" -ne 0 ]; then
    fail_probe "release-package build failed; see $OUT_DIR/probe-build.log"
  fi
  if budget_exceeded "$BUILD_STARTED" "$BUILD_BUDGET_MINUTES" 'Release build'; then fail_probe "$REASON"; fi
  STEP_BUILD="{\"mode\": \"full\", \"build_dir\": \"$(json_escape "$BUILD_DIR_REPORT")\", \"budget_minutes\": $BUILD_BUDGET_MINUTES, \"budget_base_minutes\": 90, \"budget_extension_minutes\": $BUILD_BUDGET_EXTENSION_MINUTES, \"host_load1\": $BUILD_HOST_LOAD1, \"host_cpu_count\": $BUILD_HOST_CPU_COUNT, \"host_mem_available_mb\": $BUILD_HOST_MEM_AVAILABLE_MB, \"exit_code\": 0}"
fi
write_report

# ------------------------------------------------------------- staging -----
STAGING_STARTED=$SECONDS
if [ -n "$PREFIX" ]; then
  PKG_ROOT="$PREFIX"
else
  # Staging is a build artifact, not evidence: keep it out of the
  # build-logs/pi-p5-* de-identification glob.
  PKG_ROOT="$REPO_ROOT/.build/pi-p5-staging-$(date +%Y%m%d-%H%M%S)-$$"
fi
if [ -e "$PKG_ROOT" ]; then
  fail_probe "staging prefix $PKG_ROOT already exists; the probe refuses overwrites"
fi
cmake --install "$BUILD_DIR" --prefix "$PKG_ROOT" \
    2>&1 | deidentify > "$OUT_DIR/probe-stage.log" \
  || fail_probe "cmake --install failed; see $OUT_DIR/probe-stage.log"
if budget_exceeded "$STAGING_STARTED" 60 'staging'; then fail_probe "$REASON"; fi
ZIP_PATH="$OUT_DIR/release-package.zip"
python3 - "$PKG_ROOT" "$ZIP_PATH" <<'PY' || fail_probe "release ZIP creation failed; see $OUT_DIR/probe-stage.log"
import hashlib, os, stat, sys, zipfile
from pathlib import Path
root, zip_path = Path(sys.argv[1]), Path(sys.argv[2])
with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as archive:
    for path in sorted(root.rglob("*")):
        name = path.relative_to(root).as_posix()
        if path.is_symlink():
            # zipfile otherwise follows the link and loses the relocatable
            # CPython bin/python3 -> python3.12 entry.
            info = zipfile.ZipInfo(name)
            info.create_system = 3
            info.external_attr = (stat.S_IFLNK | 0o777) << 16
            archive.writestr(info, os.readlink(path))
        elif path.is_file():
            archive.write(path, name)
digest = hashlib.sha256()
with zip_path.open("rb") as handle:
    for chunk in iter(lambda: handle.read(1 << 20), b""):
        digest.update(chunk)
zip_path.with_name(zip_path.name + ".sha256").write_text(digest.hexdigest() + "\n", encoding="utf-8")
PY
[ -f "$ZIP_PATH" ] || fail_probe "expected release ZIP was not created at $ZIP_PATH"
[ -f "$ZIP_PATH.sha256" ] || fail_probe "expected release ZIP SHA-256 sidecar was not created at $ZIP_PATH.sha256"
ZIP_BYTES=$(wc -c < "$ZIP_PATH" | tr -d ' ')
ZIP_REPORT="$(printf '%s' "$ZIP_PATH" | deidentify)"
STEP_STAGING="{\"exit_code\": 0, \"zip\": \"$(json_escape "$ZIP_REPORT")\", \"sha256_sidecar\": true, \"zip_bytes\": $ZIP_BYTES}"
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
python3 - "$ZIP_PATH" "$INSTALLED" <<'PY' || fail_probe "release ZIP extraction failed"
import os, stat, sys, zipfile
from pathlib import Path
archive_path, destination = Path(sys.argv[1]), Path(sys.argv[2])
with zipfile.ZipFile(archive_path) as archive:
    for info in archive.infolist():
        target = destination / info.filename
        if not target.resolve().is_relative_to(destination.resolve()):
            raise RuntimeError(f"archive entry escapes destination: {info.filename}")
        mode = info.external_attr >> 16
        if stat.S_ISLNK(mode):
            link_text = archive.read(info).decode("utf-8")
            link_path = Path(link_text)
            resolved_link = (link_path if link_path.is_absolute() else target.parent / link_path).resolve()
            if link_path.is_absolute() or not resolved_link.is_relative_to(destination.resolve()):
                raise RuntimeError(f"symlink escapes destination: {info.filename}")
            target.parent.mkdir(parents=True, exist_ok=True)
            os.symlink(link_text, target)
        else:
            archive.extract(info, destination)
            if mode and not info.is_dir():
                os.chmod(target, mode & 0o777)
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
ISOLATION_RC=$?
MISSING_COUNT=$(grep -c '^MISSING:' "$PROBE_OUT" || true)
if [ "$ISOLATION_RC" -ne 0 ] || [ "$MISSING_COUNT" -ne 4 ]; then
  fail_probe "isolation probe did not produce four missing-runtime results (exit $ISOLATION_RC, missing $MISSING_COUNT)"
fi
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
STEP_ISOLATION="{\"exit_code\": $ISOLATION_RC, \"child_path\": \"$(json_escape "$MINIMAL_PATH")\", \"system_node_found\": $SYSTEM_NODE_FOUND, \"system_npm_found\": $SYSTEM_NPM_FOUND, \"system_python_found\": $SYSTEM_PYTHON_FOUND}"
write_report

# --------------------------------------------------------- cold start ------
COLD_STARTED=$SECONDS
APP_EXE="$INSTALLED/bin/sicnu_geo_rs"
[ -x "$APP_EXE" ] || fail_probe "packaged app binary not found at $APP_EXE (install contract)"
mkdir -p "$RELOC_ROOT/home"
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
PACKAGE_PYTHON="$INSTALLED/libexec/sicnu-geo-rs/python/bin/python3"
[ -x "$PACKAGE_PYTHON" ] || fail_probe "packaged bundled python3 not found or not executable at $PACKAGE_PYTHON"
HARNESS_EXE="$TEST_BUILD_DIR/tests/test_python_agent_gui_delivery"
# test_python_agent_mvp sets RUNTIME_OUTPUT_DIRECTORY to the build root
# (#2106) so CI can execute it directly; it is not under tests/.
PREPARE_EXE="$TEST_BUILD_DIR/test_python_agent_mvp"
[ -x "$HARNESS_EXE" ] || fail_probe "four-way harness binary not found at $HARNESS_EXE; build --test-build-dir (tests-enabled) first"
[ -x "$PREPARE_EXE" ] || fail_probe "managed-environment prepare harness not found at $PREPARE_EXE"

MANAGED_ENV="$RELOC_ROOT/managed-env"
LANG_OUT="$OUT_DIR/delivery-fourway"
RAW_LANG_OUT="$RELOC_ROOT/delivery-raw-screenshots"
mkdir -p "$MANAGED_ENV"
SCRUBBED_TAIL() { # keep only fixed Catch2 summary lines, never prompt/model text
  grep -E '^(All tests passed|No tests ran|[0-9]+ assertions?|test cases:)' \
    "$1" 2>/dev/null | tail -n 5 > "$2" || true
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
  fail_probe "managed-env prepare failed with exit $PREPARE_RC"
else
  # Real staged Pi prefix, merged single-prefix install view (PiRuntime +
  # PiProduct components), assembled from the prepared managed stages.
  PI_PREFIX="$RELOC_ROOT/pi-install"
  NODE_BIN="$MANAGED_ROOT/pi-sdk/libexec/sicnu-geo-rs/node/node"
  NODE_MODULES="$MANAGED_ROOT/pi-sdk/libexec/sicnu-geo-rs/pi-agent/node_modules"
  if [ ! -x "$NODE_BIN" ] || [ ! -d "$NODE_MODULES" ] \
     || [ ! -f "$MANAGED_ROOT/pi-sdk/share/sicnu-geo-rs/pi-runtime.json" ] \
     || [ ! -f "$MANAGED_ROOT/pi-product/share/sicnu-geo-rs/pi-product.json" ]; then
    fail_probe "staged Pi stages incomplete"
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
    mkdir -p "$RAW_LANG_OUT"
    # SICNU_TEST_REQUIRE_PI=1: a missing/unusable Pi prefix must FAIL the Pi
    # combo, never skip it - the same fail-closed contract the .ps1 locks (O4).
    env -i "${DELIVERY_ENV[@]}" \
      "SICNU_TEST_PI_PRODUCT_PREFIX=$PI_PREFIX" \
      "SICNU_PI_P4_SCREENSHOT_DIR=$RAW_LANG_OUT" \
      "SICNU_TEST_REQUIRE_PI=1" \
      "$HARNESS_EXE" \
      'Approved Python GUI calls deliver*' \
      > "$RAW_CONSOLE" 2>&1
    DELIVERY_RC=$?
    if budget_exceeded "$DELIVERY_STARTED" 15 'offscreen delivery'; then fail_probe "$REASON"; fi
    STEP_DELIVERY="{\"harness\": \"Approved Python GUI calls deliver the raster, lineage and terminal task row\", \"exit_code\": $DELIVERY_RC, \"packaged_python\": \"$(json_escape "$PACKAGE_PYTHON")\", \"pi_prefix\": \"$(json_escape "$PI_PREFIX")\"}"
    SCRUBBED_TAIL "$RAW_CONSOLE" "$OUT_DIR/delivery-console-scrubbed.log"
    rm -f "$RAW_CONSOLE"
    if [ "$DELIVERY_RC" -eq 0 ]; then
      # Evidence policy: the harness screenshot contains a synthetic assistant
      # response line. Mask that line before the PNG enters build-logs; raw
      # copies stay under the relocation root and are never evidence artifacts.
      REDACT_PYTHON=''
      for candidate in "$MANAGED_ENV"/geospatial-v1-py312-*/bin/python; do
        [ -x "$candidate" ] && REDACT_PYTHON="$candidate"
      done
      [ -n "$REDACT_PYTHON" ] || fail_probe "managed Python unavailable for screenshot redaction"
      "$REDACT_PYTHON" -I -B - "$RAW_LANG_OUT" "$RELOC_ROOT/screenshots-raw" "$RELOC_ROOT/screenshots-sanitized" <<'PY' || fail_probe "screenshot redaction failed"
import shutil, sys
from pathlib import Path
from PIL import Image, ImageDraw
root, raw, sanitized = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
paths = sorted(root.glob("*.png"))
if not paths:
    raise RuntimeError("delivery produced no screenshots")
raw.mkdir(parents=True, exist_ok=True)
sanitized.mkdir(parents=True, exist_ok=True)
for path in paths:
    shutil.copy2(path, raw / path.name)
    image = Image.open(path).convert("RGB")
    draw = ImageDraw.Draw(image)
    model_background = image.getpixel((int(image.width * 0.70), int(image.height * 0.03)))
    # The whole model-combobox interior is masked (fixture or real model names
    # must never show); its left edge differs per language layout.
    left = 0.25 if "zh_CN" in path.name else 0.29
    draw.rectangle((int(image.width * left), int(image.height * 0.012),
                    int(image.width * 0.78), int(image.height * 0.055)), fill=model_background)
    background = image.getpixel((image.width // 2, int(image.height * 0.36)))
    if "native" in path.name:
        box = (int(image.width * 0.04), int(image.height * 0.80),
               int(image.width * 0.96), int(image.height * 0.83))
    else:
        box = (int(image.width * 0.04), int(image.height * 0.38),
               int(image.width * 0.96), int(image.height * 0.44))
    draw.rectangle(box, fill=background)
    image.save(sanitized / path.name)
PY
      mkdir -p "$LANG_OUT"
      cp "$RELOC_ROOT/screenshots-sanitized/"*.png "$LANG_OUT/" || fail_probe "sanitized screenshot publish failed"
      SCREENSHOTS_JSON="$(
        python3 -I -B - "$LANG_OUT" "$REPO_ROOT" <<'PY'
import json, re, sys
from pathlib import Path
paths = sorted(Path(sys.argv[1]).glob("*.png"))
expected = {"fourway-en-native.png", "fourway-en-pi.png",
            "fourway-zh_CN-native.png", "fourway-zh_CN-pi.png"}
if {path.name for path in paths} != expected:
    raise RuntimeError("delivery did not produce the exact four-way screenshot inventory")
def report_path(path):
    text = str(path).replace(sys.argv[2], "<repo>")
    return re.sub(r"/home/[^/\s\"]+", "<home>", text)
print(json.dumps([report_path(path) for path in paths]))
PY
      )" || fail_probe "screenshot inventory failed"
      DELIVERY_OK=1
    else
      DELIVERY_OK=0
      SCREENSHOTS_JSON='[]'
      REASON="four-way delivery harness failed with exit $DELIVERY_RC"
    fi
  fi
fi
write_report

# ------------------------------------------------------- visible rows ------
# The four-way harness proves result card + asset + mask oracle and the
# applied-language labels. The "结果界面" row additionally requires the
# result-card show-on-map CLICK and a real application-level exit/reopen, and
# the "双语" row the localized failure dialog and the localized Python task
# titles. The visible-rows harness (tests/test_pi_p5_visible_rows.cpp) drives
# exactly those sub-items per language; the reopen leg is a SECOND process
# reading the saved project, so "退出/重开仍可读取" is proven across processes.
VISIBLE_STARTED=$SECONDS
VISIBLE_EXE="$TEST_BUILD_DIR/tests/test_pi_p5_visible_rows"
[ -x "$VISIBLE_EXE" ] || fail_probe "visible-row harness binary not found at $VISIBLE_EXE; build --test-build-dir (tests-enabled) first"
VISIBLE_PROJ_ROOT="$RELOC_ROOT/visible project 验收"
rm -rf "$VISIBLE_PROJ_ROOT"
mkdir -p "$VISIBLE_PROJ_ROOT"
VISIBLE_PROJ_FILE="$VISIBLE_PROJ_ROOT/visible-delivery.qgs"
VISIBLE_EVIDENCE="$OUT_DIR/delivery-visible"
rm -rf "$VISIBLE_EVIDENCE"
mkdir -p "$VISIBLE_EVIDENCE"
VISIBLE_RC=0
for VISIBLE_LANG in en zh_CN; do
  RAW_VISIBLE="$RELOC_ROOT/visible-raw-$VISIBLE_LANG-$ISOLATION_TAG.log"
  env -i "${DELIVERY_ENV[@]}" \
    "SICNU_TEST_PI_PRODUCT_PREFIX=$PI_PREFIX" \
    "SICNU_PI_P5_VISIBLE_PHASE=deliver" \
    "SICNU_PI_P5_VISIBLE_PROJECT=$VISIBLE_PROJ_FILE" \
    "SICNU_PI_P5_VISIBLE_EVIDENCE=$RELOC_ROOT/visible-evidence-$VISIBLE_LANG" \
    "SICNU_PI_P5_VISIBLE_LANG=$VISIBLE_LANG" \
    "SICNU_PI_P5_VISIBLE_REQUIRE=1" \
    "$VISIBLE_EXE" 'Visible P5 rows deliver*' \
    > "$RAW_VISIBLE" 2>&1
  VISIBLE_RC=$?
  SCRUBBED_TAIL "$RAW_VISIBLE" "$OUT_DIR/delivery-visible-$VISIBLE_LANG-scrubbed.log"
  rm -f "$RAW_VISIBLE"
  if [ "$VISIBLE_RC" -ne 0 ]; then
    REASON="visible-row deliver ($VISIBLE_LANG) failed; see $OUT_DIR/delivery-visible-$VISIBLE_LANG-scrubbed.log"
    break
  fi
  RAW_REOPEN="$RELOC_ROOT/visible-reopen-raw-$VISIBLE_LANG-$ISOLATION_TAG.log"
  env -i "${DELIVERY_ENV[@]}" \
    "SICNU_TEST_PI_PRODUCT_PREFIX=$PI_PREFIX" \
    "SICNU_PI_P5_VISIBLE_PHASE=reopen" \
    "SICNU_PI_P5_VISIBLE_PROJECT=$VISIBLE_PROJ_FILE" \
    "SICNU_PI_P5_VISIBLE_EVIDENCE=$RELOC_ROOT/visible-evidence-$VISIBLE_LANG" \
    "SICNU_PI_P5_VISIBLE_LANG=$VISIBLE_LANG" \
    "SICNU_PI_P5_VISIBLE_REQUIRE=1" \
    "$VISIBLE_EXE" 'Visible P5 rows deliver*' \
    > "$RAW_REOPEN" 2>&1
  VISIBLE_RC=$?
  SCRUBBED_TAIL "$RAW_REOPEN" "$OUT_DIR/delivery-visible-$VISIBLE_LANG-reopen-scrubbed.log"
  rm -f "$RAW_REOPEN"
  if [ "$VISIBLE_RC" -ne 0 ]; then
    REASON="visible-row reopen ($VISIBLE_LANG) failed; see $OUT_DIR/delivery-visible-$VISIBLE_LANG-reopen-scrubbed.log"
    break
  fi
  cp "$RELOC_ROOT/visible-evidence-$VISIBLE_LANG/"*.png "$VISIBLE_EVIDENCE/" \
    || fail_probe "visible-row screenshot publish failed ($VISIBLE_LANG)"
done
if budget_exceeded "$VISIBLE_STARTED" 15 'visible-row delivery'; then fail_probe "$REASON"; fi
if [ "$VISIBLE_RC" -eq 0 ]; then
  # Exact 12-image inventory (4 four-way + 8 visible), fail closed.
  SCREENSHOTS_JSON="$(
    python3 -I -B - "$LANG_OUT" "$VISIBLE_EVIDENCE" "$REPO_ROOT" <<'PY'
import json, re, sys
from pathlib import Path
fourway = {path.name for path in sorted(Path(sys.argv[1]).glob("*.png"))}
visible = {path.name for path in sorted(Path(sys.argv[2]).glob("*.png"))}
expected_fourway = {"fourway-en-native.png", "fourway-en-pi.png",
                    "fourway-zh_CN-native.png", "fourway-zh_CN-pi.png"}
expected_visible = {f"visible-{lang}-{shot}.png"
                    for lang in ("en", "zh_CN")
                    for shot in ("job-titles", "show-on-map", "error-dialog", "reopened")}
if fourway != expected_fourway:
    raise RuntimeError(f"delivery did not produce the exact four-way screenshot inventory: {sorted(fourway)}")
if visible != expected_visible:
    raise RuntimeError(f"visible rows did not produce the exact screenshot inventory: {sorted(visible)}")
paths = sorted(Path(sys.argv[1]).glob("*.png")) + sorted(Path(sys.argv[2]).glob("*.png"))
def report_path(path):
    text = str(path).replace(sys.argv[3], "<repo>")
    return re.sub(r"/home/[^/\s\"]+", "<home>", text)
print(json.dumps([report_path(path) for path in paths]))
PY
  )" || fail_probe "screenshot inventory failed"
fi
VISIBLE_EVIDENCE_REPORT="$(printf '%s' "$VISIBLE_EVIDENCE" | deidentify)"
STEP_VISIBLE_ROWS="{\"harness\": \"Visible P5 rows deliver, display and reopen through the product Pi backend\", \"exit_code\": $VISIBLE_RC, \"languages\": [\"en\", \"zh_CN\"], \"evidence_dir\": \"$(json_escape "$VISIBLE_EVIDENCE_REPORT")\"}"
write_report

# ---------------------------------------------------- acceptance rows ------
if [ "$DELIVERY_OK" -eq 1 ] && [ "$VISIBLE_RC" -eq 0 ]; then
  ROW_SDK='passed (packaged CPython runtime + real sicnu.pi/1 protocol via the staged Pi product prefix + loopback model fixture; Pi payload bundling is Windows-only by cmake/PiRuntime.cmake; real StepFun tracked separately as P4-REAL)'
  ROW_RESULT='passed (four-way: result card assetId + GDAL 4x3 mask oracle 9 valid/4 changed/NoData 255 + result written to the project; visible-rows: show-on-map click loads the main canvas and a second process reads the saved project and re-displays the delivered asset)'
  ROW_BILINGUAL='passed (four-way: en + zh_CN applied-language checks; visible-rows: localized Python task titles and the localized display-failure dialog in en and zh_CN)'
elif [ "$DELIVERY_OK" -eq 1 ]; then
  ROW_SDK='passed (packaged CPython runtime + real sicnu.pi/1 protocol via the staged Pi product prefix + loopback model fixture; Pi payload bundling is Windows-only by cmake/PiRuntime.cmake; real StepFun tracked separately as P4-REAL)'
  ROW_RESULT="failed (four-way delivery passed; visible-rows sub-step failed — show-on-map click / project exit-reopen / task titles not proven: $REASON)"
  ROW_BILINGUAL='failed (four-way labels passed; visible-rows bilingual sub-step failed — error dialog / task titles not proven)'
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
  if [[ "$row" == failed || "$row" == partial* ]]; then STATUS='failed'; fi
done
if [ "$STATUS" = 'failed' ] && [ -z "$REASON" ]; then
  REASON='one or more acceptance rows are failed or partial; see acceptance_rows'
fi
write_report
echo "P5 probe finished: $STATUS (report: $OUT_DIR/probe-report.json)"
if [ "$STATUS" = 'failed' ]; then
  exit 2
fi
exit 0
