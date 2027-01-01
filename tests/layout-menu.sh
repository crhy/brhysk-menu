#!/bin/sh
# Hermetic launchers, categories, settings and markers for layout tests/renders.
set -eu
fixture=$(mktemp -d)
trap 'rm -rf "$fixture"' EXIT
export XDG_CONFIG_HOME="$fixture/config" XDG_DATA_HOME="$fixture/data"
export XDG_CONFIG_DIRS="$XDG_CONFIG_HOME" XDG_DATA_DIRS="$XDG_DATA_HOME"
export GSETTINGS_BACKEND=memory GSETTINGS_SCHEMA_DIR="$fixture/schema"
export BRISK_LAUNCH_MARKER="$fixture/launched" BRISK_ACTION_MARKER="$fixture/action"
mkdir -p "$XDG_CONFIG_HOME/menus" "$XDG_DATA_HOME/applications" "$GSETTINGS_SCHEMA_DIR"
cp "$BRISK_SCHEMA" "$GSETTINGS_SCHEMA_DIR/"
# libmate-menu 1.28.1 reads a setting of the panel, and aborts without its schema.
for schema in /usr/share/glib-2.0/schemas/org.mate.panel.enums.xml \
              /usr/share/glib-2.0/schemas/org.mate.panel.gschema.xml; do
    if [ -e "$schema" ]; then cp "$schema" "$GSETTINGS_SCHEMA_DIR/"; fi
done
glib-compile-schemas --strict "$GSETTINGS_SCHEMA_DIR"
# GTK finds the actual overlay theme here, including its relative imports.
if [ -n "${BRISK_OVERLAYS:-}" ]; then
    ln -s "$BRISK_OVERLAYS/usr/share/themes" "$XDG_DATA_HOME/themes"
fi
if [ -d /usr/share/glycin-loaders ]; then
    ln -s /usr/share/glycin-loaders "$XDG_DATA_HOME/glycin-loaders"
fi
ln -s /usr/share/mime "$XDG_DATA_HOME/mime"
# Icons as the desktop has them: the theme's own icon set (its index.theme
# IconTheme, from the overlays) over the system's, so renders are compared
# with the originals in real colour, not one placeholder icon (#619).
mkdir "$XDG_DATA_HOME/icons"
for dir in /usr/share/icons/* ${BRISK_OVERLAYS:+"$BRISK_OVERLAYS"/usr/share/icons/*}; do
    [ -d "$dir" ] && ln -sfn "$dir" "$XDG_DATA_HOME/icons/${dir##*/}"
done
export GTK_THEME="${BRISK_RENDER_THEME:-Adwaita}"
icons=Adwaita
if [ -n "${BRISK_OVERLAYS:-}" ] && [ -f "$BRISK_OVERLAYS/usr/share/themes/$GTK_THEME/index.theme" ]; then
    icons=$(sed -n 's/^IconTheme=//p' "$BRISK_OVERLAYS/usr/share/themes/$GTK_THEME/index.theme")
fi
mkdir -p "$XDG_CONFIG_HOME/gtk-3.0"
printf '[Settings]\ngtk-icon-theme-name=%s\n' "${icons:-Adwaita}" > "$XDG_CONFIG_HOME/gtk-3.0/settings.ini"
cat > "$XDG_CONFIG_HOME/user-dirs.dirs" <<DIRS
XDG_DOCUMENTS_DIR="$fixture/Documents"
XDG_PICTURES_DIR="$fixture/Pictures"
DIRS
mkdir "$fixture/Documents" "$fixture/Pictures"
i=0
for entry in Calculator:accessories-calculator Calendar:office-calendar Camera:camera-photo \
             Documents:x-office-document Files:system-file-manager Firefox:firefox \
             Mail:internet-mail Music:audio-x-generic Notes:accessories-text-editor \
             Settings:preferences-system Terminal:utilities-terminal Videos:video-x-generic; do
    name=${entry%%:*} icon=${entry#*:}
    cat > "$XDG_DATA_HOME/applications/app$i.desktop" <<APP
[Desktop Entry]
Type=Application
Name=$name
GenericName=Fixture application
Keywords=CAFÉTERIA;Straße;
Icon=$icon
Exec=/usr/bin/touch $BRISK_LAUNCH_MARKER
Categories=Utility;Settings;System;
Actions=Example;
[Desktop Action Example]
Name=Example action
Exec=/usr/bin/touch $BRISK_ACTION_MARKER
APP
    i=$((i + 1))
done
cat > "$XDG_CONFIG_HOME/menus/mate-applications.menu" <<'MENU'
<Menu><Name>Applications</Name><DefaultAppDirs/>
<Menu><Name>Accessories</Name><Include><Category>Utility</Category></Include></Menu>
</Menu>
MENU
cat > "$XDG_CONFIG_HOME/menus/mate-settings.menu" <<'MENU'
<Menu><Name>Settings</Name><DefaultAppDirs/>
<Menu><Name>Administration</Name>
<Menu><Name>Accessories</Name><Include><Category>Settings</Category></Include></Menu>
<Menu><Name>System</Name><Include><Category>System</Category></Include></Menu>
</Menu></Menu>
MENU
"$@"
