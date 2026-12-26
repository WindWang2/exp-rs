#!/bin/zsh
# Clean environment wrapper: sandbox-poisoned full env breaks cmake prefix detection.
# Keep the caller's HOME so the wrapper works for any user, machine or CI
# runner; only when HOME is unset, fall back to the account's home directory
# (getent is absent on some platforms, hence the guard) and finally to $PWD.
if [ -z "${HOME:-}" ]; then
  _sicnu_home=""
  if command -v getent >/dev/null 2>&1; then
    _sicnu_home="$(getent passwd "$(id -un)" 2>/dev/null | cut -d: -f6)"
  fi
  HOME="${_sicnu_home:-$PWD}"
  unset _sicnu_home
fi
export HOME
export PATH="/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
export LANG=C.UTF-8 LC_ALL=C.UTF-8 TERM=xterm
export CMAKE_BUILD_PARALLEL_LEVEL=2
exec "$@"
