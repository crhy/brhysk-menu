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

DISP=$(( ($$ % 200) + 100 ))
while [ -e "/tmp/.X11-unix/X$DISP" ] || [ -e "/tmp/.X${DISP}-lock" ]; do
    DISP=$((DISP + 1))
done

Xvfb ":$DISP" -screen 0 "$SCREEN" -nolisten tcp >"$TMP/xvfb.log" 2>&1 &
XVFB_PID=$!

i=0
while [ ! -S "/tmp/.X11-unix/X$DISP" ]; do
    i=$((i + 1))
    if [ $i -ge 50 ]; then
        echo "under-xvfb: Xvfb did not start on :$DISP" >&2
        cat "$TMP/xvfb.log" >&2
        exit 1
    fi
    kill -0 "$XVFB_PID" 2>/dev/null || {
        echo "under-xvfb: Xvfb died on :$DISP" >&2
        cat "$TMP/xvfb.log" >&2
        exit 1
    }
    sleep 0.1
done

export DISPLAY=":$DISP"
unset XAUTHORITY
export HOME="$TMP/home"
export XDG_RUNTIME_DIR="$TMP/run"
export XDG_CONFIG_HOME="$HOME/.config"
export XDG_CACHE_HOME="$HOME/.cache"
export XDG_DATA_HOME="$HOME/.local/share"
export GTK_THEME=Adwaita
export NO_AT_BRIDGE=1

if [ "$WANT_DBUS" = 1 ]; then
    export DBUS_SESSION_BUS_ADDRESS=$(dbus-daemon --session --fork --print-address)
fi

cleanup() {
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