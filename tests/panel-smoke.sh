#!/usr/bin/env bash
# Panel smoke test: TWO Brhysk menus on a panel, in a private Xvfb + private
# D-Bus session + private HOME. Passes only if the running applet binary is the
# one just built, both menus list applications, both open with a click, and the
# About window says Brhysk Menu. Fail when any of it cannot be checked.
set -u

REPO=$(cd "$(dirname "$0")/.." && pwd)
BUILD_DIR=${BUILD_DIR:-$REPO/build-gate}

log() { echo "[smoke] $*"; }
fail() { echo "[smoke] FAIL: $*" >&2; exit 1; }

# Check required programs first; name every missing one.
missing=""
for prog in ninja glib-compile-schemas dbus-daemon Xvfb mate-panel \
            xdotool xwininfo import tesseract python3; do
    command -v "$prog" >/dev/null 2>&1 || missing="$missing $prog"
done
[ -z "$missing" ] || fail "missing programs:$missing"

wait_for() { # wait_for <secs> <cmd...>
    local t=$1; shift
    local i=0
    while [ $i -lt $((t * 2)) ]; do
        if "$@" >/dev/null 2>&1; then return 0; fi
        i=$((i + 1)); sleep 0.5
    done
    return 1
}

STAGE=$BUILD_DIR/smoke-stage
rm -rf "$STAGE"; mkdir -p "$STAGE"
DESTDIR=$STAGE ninja -C "$BUILD_DIR" install >/dev/null || fail "ninja install"
PREFIX=$STAGE/usr
BUILT=$BUILD_DIR/src/mate-applet/brisk-menu
[ -x "$BUILT" ] || fail "no built brisk-menu in $BUILD_DIR"
APPLET_BIN=$PREFIX/libexec/brisk-menu
[ -x "$APPLET_BIN" ] || fail "applet binary missing: $APPLET_BIN"
log "applet binary: $APPLET_BIN"

HOME=$STAGE/home
mkdir -p "$HOME/.local/share/applications" "$HOME/.config/dconf" "$PREFIX/share/applications" "$STAGE/run"
chmod 700 "$STAGE/run"
export HOME XDG_CONFIG_HOME=$HOME/.config XDG_CACHE_HOME=$HOME/.cache XDG_DATA_HOME=$HOME/.local/share
export XDG_RUNTIME_DIR=$STAGE/run
export XDG_DATA_DIRS=/usr/local/share:/usr/share
export GTK_THEME=Adwaita
export GSETTINGS_SCHEMA_DIR=$PREFIX/share/glib-2.0/schemas:/usr/share/glib-2.0/schemas
glib-compile-schemas "$PREFIX/share/glib-2.0/schemas" || fail "compile schemas"

write_app() { # write_app <tag> <name> <icon>
    cat > "$HOME/.local/share/applications/brisk-test-$1.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Brisk Test $2
Exec=touch $HOME/launch-$1
Icon=$3
Terminal=false
Categories=Utility;
EOF
}
write_app terminal Terminal utilities-terminal
write_app files Files system-file-manager
write_app web Web web-browser

export DBUS_SESSION_BUS_ADDRESS=$(dbus-daemon --session --fork --print-address) || fail "dbus"
DISP=$(( (RANDOM % 10) + 40 ))
export DISPLAY=:$DISP
Xvfb :$DISP -screen 0 1280x800x24 >/dev/null 2>&1 & XVFB_PID=$!
wait_for 6 test -S "/tmp/.X11-unix/X$DISP" || fail "Xvfb :$DISP did not start"

gsettings set org.mate.panel toplevel-id-list "['top-panel']"
gsettings set org.mate.panel object-id-list "['brisk-a','brisk-b']"
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-a/ toplevel-id top-panel
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-a/ object-type applet
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-a/ applet-iid BriskMenu
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-a/ position 0
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-a/ locked true
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-b/ toplevel-id top-panel
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-b/ object-type applet
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-b/ applet-iid BriskMenu
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-b/ position 1
gsettings set org.mate.panel.object:/org/mate/panel/objects/brisk-b/ locked true
gsettings set org.mate.panel.toplevel:/org/mate/panel/toplevels/top-panel/ orientation bottom
gsettings set org.mate.panel.toplevel:/org/mate/panel/toplevels/top-panel/ size 40
gsettings set org.mate.interface icon-theme Adwaita

cleanup() {
    [ -n "${PANEL_PID:-}" ] && kill "$PANEL_PID" 2>/dev/null
    [ -n "${HOST_PID:-}" ] && kill "$HOST_PID" 2>/dev/null
    [ -n "${APPLET_PID:-}" ] && kill "$APPLET_PID" 2>/dev/null
    [ -n "${XVFB_PID:-}" ] && kill "$XVFB_PID" 2>/dev/null
}
trap cleanup EXIT

# The built factory hosts both menus; mate-panel runs alongside it.
"$APPLET_BIN" >"$STAGE/brisk.log" 2>&1 & APPLET_PID=$!
wait_for 6 kill -0 "$APPLET_PID" || fail "applet factory did not start"
exe=$(readlink -f /proc/$APPLET_PID/exe) || fail "cannot read /proc/$APPLET_PID/exe"
[ "$exe" = "$(readlink -f "$APPLET_BIN")" ] || fail "applet runs $exe, not $APPLET_BIN"
log "applet binary confirmed via /proc/$APPLET_PID/exe"

mate-panel >"$STAGE/mp.log" 2>&1 & PANEL_PID=$!
python3 "$REPO/tests/panel-host.py" >"$STAGE/host.log" 2>&1 & HOST_PID=$!
wait_for 10 sh -c 'xdotool search --name BriskPanel0 >/dev/null && xdotool search --name BriskPanel1 >/dev/null'

# mate-panel cannot load the BriskMenu applets (panel-host.py embeds them in
# its own sockets) and pops a modal error dialog over the menus; close it so
# the menu popups draw and can be read.
for _ in 1 2 3 4 5 6 7 8; do
    err=$(xdotool search --name "Error" 2>/dev/null | head -1)
    [ -z "$err" ] && break
    xdotool windowclose "$err" 2>/dev/null
    sleep 0.3
done

W0=$(xdotool search --name "BriskPanel0" | head -1)
W1=$(xdotool search --name "BriskPanel1" | head -1)
if [ -z "$W0" ] || [ -z "$W1" ]; then
    log "host log:"; sed 's/^/[smoke] host /' "$STAGE/host.log" >&2
    log "panel log:"; sed 's/^/[smoke] panel /' "$STAGE/mp.log" >&2
    log "window list:"; xwininfo -root -tree 2>&1 | sed 's/^/[smoke] win /' >&2
    fail "menu host windows missing"
fi
eval "$(xdotool getwindowgeometry --shell "$W0")"; X0=$X; Y0=$Y
eval "$(xdotool getwindowgeometry --shell "$W1")"; X1=$X; Y1=$Y

popup_win() { # popup_win -> the largest viewable window (the open menu popup)
    local i=0 w best="" best_area=0 area
    while [ $i -lt 8 ]; do
        best=""; best_area=0
        for w in $(xdotool search --name "brisk-menu"; xdotool search --name "Brhysk Menu"); do
            xwininfo -id "$w" 2>/dev/null | grep -q "Map State: IsViewable" || continue
            eval "$(xdotool getwindowgeometry --shell "$w")"
            area=$((WIDTH * HEIGHT))
            if [ "$area" -gt "$best_area" ]; then best_area=$area; best=$w; fi
        done
        [ "$best_area" -gt 10000 ] && { echo "$best"; return 0; }
        i=$((i + 1)); sleep 0.4
    done
    [ -n "$best" ] && echo "$best"
}

launch_from() { # launch_from -> search the open menu for an app and launch it
    local name=$1 marker=$2
    local win
    win=$(popup_win); [ -n "$win" ] || fail "menu popup not found"
    eval "$(xdotool getwindowgeometry --shell "$win")"
    # click the search entry at the top of the menu, type, and activate
    xdotool mousemove $((X + 120)) $((Y + 15)); xdotool click 1; sleep 0.3
    xdotool type "$name"; sleep 0.5
    xdotool key Return
    wait_for 6 test -f "$HOME/$marker" || fail "menu did not list/launch $name"
}

menu_lists_app() { # menu_lists_app <want> -> open the "all" category of the open
                   # menu and confirm the app list actually contains the app; the
                   # first menu's own list is empty when the two menus share one.
    local want=$1 win i=0 png=$STAGE/list-$$.png text
    win=$(popup_win); [ -n "$win" ] || fail "menu popup not found"
    eval "$(xdotool getwindowgeometry --shell "$win")"
    xdotool mousemove $((X + 30)) $((Y + 86)); xdotool click 1; sleep 0.8
    while [ $i -lt 8 ]; do
        eval "$(xdotool getwindowgeometry --shell "$win")"
        import -window root -crop "${WIDTH}x${HEIGHT}+${X}+${Y}" "$png" >/dev/null 2>&1
        text=$(tesseract "$png" - --psm 4 2>/dev/null)
        if echo "$text" | grep -qi "$want"; then return 0; fi
        i=$((i + 1)); sleep 0.5
    done
    fail "menu does not list $want (OCR: $(echo "$text" | tr '\n' ' '))"
}

# Menu 1: open with a click on the first menu button. Its own app list must
# contain the apps; with a shared list the first menu ends up empty.
xdotool mousemove $((X0 + 40)) $((Y0 + 20)); xdotool click 1; sleep 1
log "menu 1 open"
menu_lists_app "Brisk Test Terminal"
launch_from "Brisk Test Terminal" launch-terminal

# Menu 2: open with a click on the second menu button and launch from it.
xdotool key Escape; sleep 0.4
xdotool mousemove $((X1 + 40)) $((Y1 + 20)); xdotool click 1; sleep 1
log "menu 2 open"
menu_lists_app "Brisk Test Files"
launch_from "Brisk Test Files" launch-files

# About: right click the first button, pick About, confirm the window title.
xdotool mousemove $((X0 + 40)) $((Y0 + 20)); xdotool click 3; sleep 0.5
xdotool key Down Down Down Down Return
wait_for 6 sh -c "for w in \$(xdotool search --pid $APPLET_PID); do n=\$(xdotool getwindowname \$w); case \"\$n\" in *'Brhysk Menu'*) exit 0;; esac; done; exit 1" \
    || fail "About window does not say Brhysk Menu"
log "About window says Brhysk Menu"

# Super: a tap opens the menu. Held for a mouse button or another key it belongs
# to the window manager, whatever the lock keys are, and the menu stays shut.
open_menus() {
    local w n=0
    for w in $(xdotool search --name "^brisk-menu$"); do
        xwininfo -id "$w" 2>/dev/null | grep -q "Map State: IsViewable" || continue
        eval "$(xdotool getwindowgeometry --shell "$w")"
        [ $((WIDTH * HEIGHT)) -gt 10000 ] && n=$((n + 1))
    done
    echo "$n"
}
xdotool mousemove 700 500
[ "$(open_menus)" = 0 ] || fail "a menu is open before the Super test"
for lock in without with; do
    [ "$lock" = with ] && xdotool key Num_Lock
    for button in 1 3; do
        xdotool keydown super; sleep 0.1; xdotool mousedown $button; sleep 0.1
        xdotool mousemove_relative 20 0 mouseup $button; sleep 0.1; xdotool keyup super; sleep 0.6
        [ "$(open_menus)" = 0 ] || fail "Super with button $button opens the menu ($lock Num Lock)"
    done
    xdotool key super+x; sleep 0.6
    [ "$(open_menus)" = 0 ] || fail "Super+x opens the menu ($lock Num Lock)"
done
xdotool key super; sleep 0.8   # both menus of this panel have the key
[ "$(open_menus)" -ge 1 ] || fail "Super does not open the menu"
log "Super opens the menu only on a tap"

log "PASS"