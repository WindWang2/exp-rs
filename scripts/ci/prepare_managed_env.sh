#!/usr/bin/env bash
# prepare_managed_env.sh — POSIX/Linux twin of prepare_managed_env.ps1
# (GOAL-06 WP-C). Stages python-runtime / pi-sdk / pi-product into
# build-managed/ (or --root) using the pinned prepare scripts, idempotently:
# a run where every stage passes its own freshness-aware --verify-stage
# prints exactly "unchanged" and exits 0.
#
# Usage:
#   scripts/ci/prepare_managed_env.sh [--root build-managed] [--offline]
# Exit codes: 0 ok / unchanged; 1 prepare or verify failure; 2 usage error.
set -euo pipefail

ROOT_ARG="build-managed"
OFFLINE=0
while [ $# -gt 0 ]; do
  case "$1" in
    --root)    ROOT_ARG="$2"; shift 2 ;;
    --offline) OFFLINE=1; shift ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
cd "$REPO_ROOT"

PYTHON=""
for cand in python3 python; do
  if command -v "$cand" >/dev/null 2>&1; then PYTHON="$cand"; break; fi
done
[ -n "$PYTHON" ] || { echo "python3/python not found on PATH" >&2; exit 2; }

# Root must resolve inside the repository (never write user-level dirs).
# Resolve PHYSICALLY before creating anything: a symlinked Root inside the
# repo must not pass a textual prefix check and escape outside.
REPO_PHYS="$(cd "$REPO_ROOT" && pwd -P)"
if command -v realpath >/dev/null 2>&1; then
  ROOT_PATH="$(realpath -m -- "$ROOT_ARG")"
elif [ -d "$ROOT_ARG" ]; then
  ROOT_PATH="$(cd "$ROOT_ARG" && pwd -P)"
else
  parent="$(dirname "$ROOT_ARG")"
  [ -d "$parent" ] || { echo "Root parent does not exist: $parent" >&2; exit 2; }
  ROOT_PATH="$(cd "$parent" && pwd -P)/$(basename "$ROOT_ARG")"
fi
case "$ROOT_PATH" in
  "$REPO_PHYS"/*) ;;
  *) echo "Root must resolve inside the repository: $ROOT_PATH" >&2; exit 2 ;;
esac
mkdir -p "$ROOT_PATH"

CACHE_DIR="$ROOT_PATH/cache"
mkdir -p "$CACHE_DIR"

verify_stage() { # $1=dir $2=script; rest=extra
  local dir="$1" script="$2"; shift 2
  [ -d "$dir" ] || return 1
  "$PYTHON" "$script" --verify-stage "$dir" "$@" >/dev/null 2>&1
}

rebuilt=""
failed=""

prepare_one() { # $1=name $2=script; rest=extra
  local name="$1" script="$2"; shift 2
  local stage_dir="$ROOT_PATH/$name"
  if verify_stage "$stage_dir" "$script" "$@"; then
    echo "verified: $name"
    return 0
  fi
  if [ -e "$stage_dir" ]; then
    case "$(cd "$(dirname "$stage_dir")" && pwd)/$(basename "$stage_dir")" in
      "$ROOT_PATH"/*) rm -rf "$stage_dir" ;;
      *) echo "refusing to remove path outside Root: $stage_dir" >&2; return 2 ;;
    esac
  fi
  local args=("$script" --destination "$stage_dir" --cache-dir "$CACHE_DIR" "$@")
  if [ "$OFFLINE" = "1" ]; then args+=(--offline); fi
  # prepare_pi_product.py takes no --cache-dir; strip it for that script.
  case "$script" in
    *prepare_pi_product.py)
      args=("$script" --destination "$stage_dir" "$@")
      ;;
  esac
  echo ">> $PYTHON ${args[*]}"
  if ! "$PYTHON" "${args[@]}"; then
    echo "FAILED: $name prepare"
    failed="$failed $name"
    return 0
  fi
  if ! verify_stage "$stage_dir" "$script" "$@"; then
    echo "FAILED: $name verify after prepare"
    failed="$failed $name"
    return 0
  fi
  rebuilt="$rebuilt $name"
}

prepare_one python-runtime scripts/prepare_python_runtime.py
prepare_one pi-sdk scripts/prepare_pi_runtime.py
prepare_one pi-product scripts/prepare_pi_product.py --sdk-stage "$ROOT_PATH/pi-sdk"

if [ -n "$failed" ]; then
  echo "managed env incomplete:$failed"
  exit 1
fi

if [ -z "$rebuilt" ]; then
  echo "unchanged"
  exit 0
fi

cat > "$ROOT_PATH/managed-env.json" <<EOF
{
  "schema": "sicnu.managed-env/1",
  "prepared_at": "$(date -u '+%Y-%m-%dT%H:%M:%SZ')",
  "stages": ["python-runtime", "pi-sdk", "pi-product"],
  "offline": $([ "$OFFLINE" = "1" ] && echo true || echo false)
}
EOF
echo "prepared:$rebuilt"
exit 0
