<p align="center"><img src="data/icons/brhysk-menu-256.png" width="128" alt="Spaced Linux logo"></p>

Brhysk Menu
===========

**The menu of [Spaced Linux](https://spacedlinux.com).** Fast, keyboard friendly, and it works on any MATE desktop.

Brhysk Menu is a fork of [Brisk Menu](https://github.com/getsolus/brisk-menu) by [Solus](https://getsol.us/) and [Ubuntu MATE](https://ubuntu-mate.org/). Brisk isn't maintained anymore, and Spaced Linux uses it every day, so we're keeping it going here. All the credit for the original goes to Ikey Doherty and the Brisk Menu developers. Thanks!

![The menu](.github/main.png)

What's new since Brisk Menu 0.6.2
---------------------------------

 - Two menus on the same panel both work, the first one used to end up empty
 - Change the menu button icon with a right click, and restore the default the same way
 - Edit Menus opens Mozo first, then MenuLibre or Alacarte
 - Launching an app's own action twice doesn't use freed memory anymore
 - Right click an app for Properties, Change Icon, Uninstall and Check for Updates, done by the menu itself on any distro (apt, dnf, zypper, pacman, eopkg and Flatpak)

Switching from Brisk Menu
-------------------------

Only the name people see has changed. The program is still called `brisk-menu` inside, with the same applet ID and the same settings (`com.solus-project.brisk-menu`), so your panel, favourites and themes stay the way they are. It replaces Brisk Menu, so don't install both.

Features
--------

 - Keyboard centric (mice welcome too, of course)
 - Hotkey support (defaults to <kbd>Super</kbd>, configurable in gsettings)
 - Stupid-fast
 - Efficient, useful searching with prioritised listings
 - Modular backend design split from the frontend, allowing new backends in future
   (hint: the frontend is not tied to `.desktop` files)
 - Context menus for `.desktop` actions (incognito mode, etc.)
 - Pin shortcuts to the `Favorites` backend and directly to the desktop using the context menu (unpin too!)
 - Drag a favorite onto another to change their order, in the list, the grids and the Mint rail
 - Configurable label (hide/text)
 - Automatically adapt to vertical panels
 - Automatically reload
 - Filter via categories
 - Session/screensaver controls
 - Drag & drop support for launchers
 - Sidebar launcher support
 - GTK3 + CSS styling options
 - Optional per-theme menu layouts; see the [Spaced layout integration guide](docs/spaced-integration-619.md)
 - Fully correct `X11` WM integration (grab policy and window types)
 - Change the button icon with a right click (and put the default back)
 - More than one menu on the same panel
 - Not Python.

![Right click menu](.github/context.png)

Building
--------

You need GTK 3.18 or newer, MATE 1.22 or newer (with the panel applet, menu and notify development files), `meson` and `ninja`.

```bash
git clone https://github.com/crhy/brhysk-menu
cd brhysk-menu
meson setup build --buildtype plain --prefix=/usr
ninja -C build
sudo ninja -C build install
```

Bugs
----

Found one? [Open an issue here](https://github.com/crhy/brhysk-menu/issues), on any distro.

License
-------

Copyright © 2016-2020 Brisk Menu Developers
Copyright © 2026 rhY Thornton and Spaced Linux contributors

Brhysk Menu is available under the terms of the `GPL-2.0` license, same as Brisk Menu.

The `brisk_system-log-out-symbolic.svg` icon is a copy of `application-exit-symbolic.svg`
to use within Brisk.

This icon is copyright © Sam Hewitt, from the [Paper Icons](https://github.com/snwh/paper-icon-theme) theme, available
under the terms of the [CC-BY-SA-4.0 license](https://creativecommons.org/licenses/by-sa/4.0/).
