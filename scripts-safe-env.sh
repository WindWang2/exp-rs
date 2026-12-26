#!/bin/zsh
# Clean environment wrapper: sandbox-poisoned full env breaks cmake prefix detection.
# derive the invoking user's home rather than hardcoding one machine's
# user — fall back to the inherited HOME only if the lookup fails
_passwd_home="$(getent passwd "$(id -un)" 2>/dev/null | cut -d: -f6)"
export HOME="${_passwd_home:-${HOME:-/tmp}}"
unset _passwd_home
export PATH="/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
export LANG=C.UTF-8 LC_ALL=C.UTF-8 TERM=xterm
export CMAKE_BUILD_PARALLEL_LEVEL=2
exec "$@"
