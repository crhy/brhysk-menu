#!/bin/sh
# Run via under-xvfb.sh, which supplies disposable XDG directories.
set -eu
XDG_CONFIG_HOME=$(mktemp -d)
export XDG_CONFIG_HOME
export XDG_DATA_HOME="$XDG_CONFIG_HOME/data"
trap 'rm -rf "$XDG_CONFIG_HOME"' EXIT
export XDG_CONFIG_DIRS="$XDG_CONFIG_HOME"
export XDG_DATA_DIRS="$XDG_DATA_HOME"
export GSETTINGS_BACKEND=memory GSETTINGS_SCHEMA_DIR="$XDG_CONFIG_HOME"
mkdir -p "$XDG_CONFIG_HOME/menus" "$XDG_DATA_HOME/applications"
cp "$BRISK_SCHEMA" "$GSETTINGS_SCHEMA_DIR/"
# libmate-menu 1.28.1 reads a setting of the panel, and aborts without its schema.
for schema in /usr/share/glib-2.0/schemas/org.mate.panel.enums.xml \
              /usr/share/glib-2.0/schemas/org.mate.panel.gschema.xml; do
    if [ -e "$schema" ]; then cp "$schema" "$GSETTINGS_SCHEMA_DIR/"; fi
done
glib-compile-schemas "$GSETTINGS_SCHEMA_DIR"
cat >"$XDG_DATA_HOME/applications/example.desktop" <<'APP'
[Desktop Entry]
Type=Application
Name=Example
GenericName=Image Editor
Keywords=CAFÉTERIA;Straße;
Exec=/bin/true
Categories=Game;Settings;System;
APP
# A second launcher for ordering checks, outside the two fixture categories.
cat >"$XDG_DATA_HOME/applications/pro.desktop" <<'APP'
[Desktop Entry]
Type=Application
Name=ExamplePro
Exec=/bin/true
APP
cat >"$XDG_CONFIG_HOME/menus/mate-applications.menu" <<'MENU'
<Menu><Name>Applications</Name><DefaultAppDirs/>
<Menu><Name>Games</Name><Include><Category>Game</Category></Include></Menu>
</Menu>
MENU
cat >"$XDG_CONFIG_HOME/menus/mate-settings.menu" <<'MENU'
<Menu><Name>Settings</Name><DefaultAppDirs/>
<Menu><Name>Administration</Name>
<Menu><Name>First</Name><Include><Category>Settings</Category></Include></Menu>
<Menu><Name>Second</Name><Include><Category>System</Category></Include></Menu>
</Menu></Menu>
MENU
"$1"
