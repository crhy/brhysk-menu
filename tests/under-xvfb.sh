#!/bin/sh
# Run a command in a private Xvfb with a hermetic environment: a fixed screen
# size, its own HOME and XDG_RUNTIME_DIR, and the Adwaita theme, so the result
# does not depend on what the host happens to have. --dbus starts a private
# session bus in that same environment, so dbus-activated services (dconf)
# also use the private HOME. Variables the caller already set (BRISK_SCHEMA,
# sanitizer options) are kept. Usage: under-xvfb.sh [--dbus] -- command args...
set -u

WANT_DBUS=0
if [ "${1:-}" = "--dbus" ]; then
    WANT_DBUS=1
    shift
fi

SCREEN=${SCREEN:-1280x1024x24}

TMP=$(mktemp -d) || exit 1
mkdir -p "$TMP/home" "$TMP/run"

# Pick a free display, retrying on collision; a lock without a socket is a
# dead server's leftover and is cleared.
XVFB_PID=""
DISP=0
i=0
while :; do
    DISP=$(( ($$ + i) % 800 + 100 ))
    i=$((i + 1))
    [ -e "/tmp/.X11-unix/X$DISP" ] && continue
    if [ -e "/tmp/.X${DISP}-lock" ] && [ ! -S "/tmp/.X11-unix/X$DISP" ]; then
        rm -f "/tmp/.X${DISP}-lock"
    fi
    Xvfb ":$DISP" -screen 0 "$SCREEN" -nolisten tcp >"$TMP/xvfb.log" 2>&1 &
    XVFB_PID=$!
    j=0
    while [ ! -S "/tmp/.X11-unix/X$DISP" ]; do
        j=$((j + 1))
        if [ $j -ge 50 ]; then
            break
        fi
        kill -0 "$XVFB_PID" 2>/dev/null || break
        sleep 0.1
    done
    if [ -S "/tmp/.X11-unix/X$DISP" ]; then
        break
    fi
    kill "$XVFB_PID" 2>/dev/null
    wait "$XVFB_PID" 2>/dev/null
    if [ $i -ge 20 ]; then
        echo "under-xvfb: no free display found" >&2
        cat "$TMP/xvfb.log" >&2
        exit 1
    fi
done

export DISPLAY=":$DISP"
unset XAUTHORITY
export HOME="$TMP/home"
export XDG_RUNTIME_DIR="$TMP/run"
export XDG_CONFIG_HOME="$HOME/.config"
export XDG_CACHE_HOME="$HOME/.cache"
export XDG_DATA_HOME="$HOME/.local/share"
# Private temp dir: the tests build fixed paths under g_get_tmp_dir(), so a
# shared TMPDIR lets concurrent runs overwrite each other's desktop files.
export TMPDIR="$TMP"
export GTK_THEME=Adwaita
export NO_AT_BRIDGE=1

DBUS_PID=""
if [ "$WANT_DBUS" = 1 ]; then
    # Run the bus as a tracked child (not --fork, which orphans it) so cleanup
    # takes the bus - and the gvfsd services it activated - down with the test.
    dbus-daemon --session --print-address >"$TMP/run/bus.addr" 2>"$TMP/run/bus.err" &
    DBUS_PID=$!
    j=0
    while [ ! -s "$TMP/run/bus.addr" ]; do
        j=$((j + 1))
        [ $j -ge 50 ] && break
        kill -0 "$DBUS_PID" 2>/dev/null || break
        sleep 0.1
    done
    export DBUS_SESSION_BUS_ADDRESS=$(cat "$TMP/run/bus.addr")
fi

cleanup() {
    [ -n "$DBUS_PID" ] && kill "$DBUS_PID" 2>/dev/null
    kill "$XVFB_PID" 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT

[ "${1:-}" = "--" ] && shift

"$@"
RET=$?
if [ $RET -ne 0 ]; then
    echo "under-xvfb: command failed ($RET); Xvfb log:" >&2
    cat "$TMP/xvfb.log" >&2
fi
exit $RET