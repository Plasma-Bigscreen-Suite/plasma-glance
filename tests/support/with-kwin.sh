#!/bin/sh
# Runs "$@" as a Wayland client of a private, headless KWin (virtual backend, own session bus).
# Every directory KWin or the client may write to is a fresh temporary one: HOME, XDG_RUNTIME_DIR,
# XDG_CONFIG_HOME, XDG_CACHE_HOME, XDG_STATE_HOME and XDG_DATA_HOME. The script refuses to start
# KWin unless all of them point inside that directory. It never touches a real display or bus.
set -eu
if ! command -v kwin_wayland >/dev/null 2>&1; then
    echo "kwin_wayland is not installed" >&2
    exit "${GLANCE_NO_KWIN_EXIT:-77}"
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/run" "$tmp/home/.config" "$tmp/home/.cache" "$tmp/home/.local/state" "$tmp/home/.local/share"
chmod 700 "$tmp/run"
HOME="$tmp/home"
XDG_RUNTIME_DIR="$tmp/run"
XDG_CONFIG_HOME="$tmp/home/.config"
XDG_CACHE_HOME="$tmp/home/.cache"
XDG_STATE_HOME="$tmp/home/.local/state"
XDG_DATA_HOME="$tmp/home/.local/share"
export HOME XDG_RUNTIME_DIR XDG_CONFIG_HOME XDG_CACHE_HOME XDG_STATE_HOME XDG_DATA_HOME
unset WAYLAND_DISPLAY DISPLAY WAYLAND_SOCKET XDG_SESSION_ID XDG_SEAT XDG_VTNR
for dir in "$HOME" "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME" "$XDG_DATA_HOME"; do
    case "$dir" in
        "$tmp"/*) ;;
        *)
            echo "with-kwin.sh: $dir is outside $tmp; refusing to start KWin" >&2
            exit 1
            ;;
    esac
done
# The client's own settings (offscreen, software Quick) must not reach KWin. The script below is
# expanded by the inner shell. No exec: the trap removes the temporary directory afterwards.
rc=0
# shellcheck disable=SC2016
dbus-run-session -- sh -c '
    env -u QT_QPA_PLATFORM -u QT_QUICK_BACKEND KWIN_COMPOSE=Q kwin_wayland --virtual --no-lockscreen --no-global-shortcuts --width 1920 --height 1080 --socket glance-test >"$XDG_RUNTIME_DIR/kwin.log" 2>&1 &
    kwin=$!
    i=0
    while [ ! -S "$XDG_RUNTIME_DIR/glance-test" ] && [ "$i" -lt 100 ]; do
        sleep 0.2
        i=$((i + 1))
    done
    if [ ! -S "$XDG_RUNTIME_DIR/glance-test" ]; then
        echo "KWin did not start:" >&2
        cat "$XDG_RUNTIME_DIR/kwin.log" >&2
        kill "$kwin" 2>/dev/null
        exit 1
    fi
    rc=0
    WAYLAND_DISPLAY=glance-test QT_QPA_PLATFORM=wayland QT_QUICK_BACKEND=software "$@" || rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "KWin log:" >&2
        cat "$XDG_RUNTIME_DIR/kwin.log" >&2
    fi
    kill "$kwin" 2>/dev/null
    wait "$kwin" 2>/dev/null
    exit "$rc"' sh "$@" || rc=$?
exit "$rc"
