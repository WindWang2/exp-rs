#!/bin/sh
# GCC 16.2.1 on this toolchain intermittently dies with "internal compiler
# error: segfault" on Qt/QGIS template-heavy TUs. Two contributing factors:
# front-end recursion depth (raise the soft stack limit) and the initial
# stack offset, which shifts with inherited environment size — builds
# launched from wrapper environments (IDEs, AppImages) carry kilobytes of
# extra variables that push borderline compiles over. The launcher therefore
# (a) raises the limit, (b) removes only known desktop/session noise while
# preserving compiler, linker, search-path and ccache configuration, and
# (c) retries only stderr that names a transient ICE/killed-worker shape.
# Deterministic compile errors are printed once and returned immediately.
ulimit -s 262144 2>/dev/null || ulimit -s unlimited 2>/dev/null || true

# Cross-worktree cache sharing (#2353): preprocessed output embeds absolute
# paths in its line markers, so the same translation unit hashes differently
# per checkout and ccache never hits across worktrees. ccache's base_dir
# rewriting normalises those paths relative to the tree root, making hashes
# tree-independent. The root is derived from the build CWD layout
# (<tree>/.build/<preset>); non-matching layouts and an explicit operator
# CCACHE_BASEDIR are left untouched.
case ${CCACHE_BASEDIR:+set} in
    set) ;;
    *)
        case $PWD in
            */.build/*)
                export CCACHE_BASEDIR=${PWD%/.build/*}
                ;;
        esac
        ;;
esac

log=$(mktemp "${TMPDIR:-/tmp}/raise-compiler-stack.XXXXXX") || {
    echo "raise-compiler-stack: cannot allocate stderr log" >&2
    exit 1
}
trap 'rm -f "$log"' 0

run_trimmed() {
    env \
        -u APPIMAGE -u APPDIR -u ARGV0 -u OWD \
        -u CLION_IDE -u JETBRAINS_IDE -u VSCODE_IPC_HOOK -u VSCODE_PID \
        -u ELECTRON_RUN_AS_NODE \
        -u DBUS_SESSION_BUS_ADDRESS -u DBUS_STARTER_ADDRESS \
        -u DBUS_STARTER_BUS_TYPE -u SESSION_MANAGER \
        -u DESKTOP_SESSION -u GNOME_DESKTOP_SESSION_ID -u KDE_FULL_SESSION \
        -u DISPLAY -u WAYLAND_DISPLAY -u XAUTHORITY \
        -u XDG_CURRENT_DESKTOP -u XDG_SESSION_DESKTOP -u XDG_SESSION_TYPE \
        -u XDG_MENU_PREFIX -u GTK_MODULES -u LS_COLORS \
        "$@"
}

attempt=0
max=12
status=0
while [ "$attempt" -lt "$max" ]; do
    run_trimmed "$@" 2>"$log"
    status=$?
    if [ "$status" -eq 0 ]; then
        exit 0
    fi

    if ! grep -Eiq 'internal compiler error|Killed signal' "$log"; then
        cat "$log" >&2
        exit "$status"
    fi

    cat "$log" >&2
    attempt=$((attempt + 1))
    if [ "$attempt" -lt "$max" ]; then
        printf '%s\n' \
            "raise-compiler-stack: transient compiler crash; retry $attempt/$((max - 1))" >&2
    fi
done
exit $status
