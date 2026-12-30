# Spaced #619: menu layout integration

Brhysk provides one new setting in the existing, non-relocatable schema:

```text
Schema: com.solus-project.brisk-menu
Path:   /com/solus-project/brisk-menu/
Key:    layout
Type:   string
Default: 'default'
```

Install the updated schema with the menu and compile the schemas before using
the key. For example, the Spaced theme switcher can apply Windows 11 with:

```sh
gsettings set com.solus-project.brisk-menu layout 'win11'
```

Changes take effect immediately in running panel applets, including an open
menu. No panel restart is needed. All applets use the same existing schema.
Favorites, application actions, search, categories and session actions use the
existing backends. Layout changes do not alter the user's Favorites.

`default` keeps the original classic/dash/automatic `window-type` selection,
`search-position`, sizing and behavior. Named layouts take precedence over
`window-type` and `search-position`, without overwriting either setting. They
provide their own sizes and arrangement; GTK supplies their colors, borders
and typography. The existing `dark-theme` preference continues to apply.

Restore the legacy behavior with:

```sh
gsettings reset com.solus-project.brisk-menu layout
```

## Exact theme mapping

These are all 17 IDs from the supplied Spaced 1.27
`usr/share/spaced-themes/themes.json`. The GTK theme column is also the theme
used for the linked renders. Both light and dark variants share an arrangement.

| Spaced theme ID | Exact `layout` value | GTK theme | Normal render | 4K render |
| --- | --- | --- | --- | --- |
| `spaced-clear` | `default` | `Spaced-Clear` | [PNG](screenshots/619/spaced-clear.png) | [PNG](screenshots/619/4k/spaced-clear.png) |
| `linux-dark` | `default` | `Spaced-Linux-Dark` | [PNG](screenshots/619/linux-dark.png) | [PNG](screenshots/619/4k/linux-dark.png) |
| `linux-light` | `default` | `Spaced-Linux-Light` | [PNG](screenshots/619/linux-light.png) | [PNG](screenshots/619/4k/linux-light.png) |
| `macos` | `macos` | `Spaced-MacOS` | [PNG](screenshots/619/macos.png) | [PNG](screenshots/619/4k/macos.png) |
| `win311` | `win311` | `Spaced-Win311` | [PNG](screenshots/619/win311.png) | [PNG](screenshots/619/4k/win311.png) |
| `winxp` | `winxp` | `Spaced-WinXP` | [PNG](screenshots/619/winxp.png) | [PNG](screenshots/619/4k/winxp.png) |
| `win7` | `win7` | `Spaced-Win7` | [PNG](screenshots/619/win7.png) | [PNG](screenshots/619/4k/win7.png) |
| `win7-aero-dark` | `win7` | `Spaced-Win7Aero-Dark` | [PNG](screenshots/619/win7-aero-dark.png) | [PNG](screenshots/619/4k/win7-aero-dark.png) |
| `ubuntu` | `ubuntu` | `Spaced-Ubuntu` | [PNG](screenshots/619/ubuntu.png) | [PNG](screenshots/619/4k/ubuntu.png) |
| `mint` | `mint` | `Spaced-Mint` | [PNG](screenshots/619/mint.png) | [PNG](screenshots/619/4k/mint.png) |
| `win11-light` | `win11` | `Spaced-Win11-Light` | [PNG](screenshots/619/win11-light.png) | [PNG](screenshots/619/4k/win11-light.png) |
| `win11-dark` | `win11` | `Spaced-Win11-Dark` | [PNG](screenshots/619/win11-dark.png) | [PNG](screenshots/619/4k/win11-dark.png) |
| `geoworks` | `geoworks` | `Spaced-Geoworks` | [PNG](screenshots/619/geoworks.png) | [PNG](screenshots/619/4k/geoworks.png) |
| `android` | `android` | `Spaced-Android` | [PNG](screenshots/619/android.png) | [PNG](screenshots/619/4k/android.png) |
| `hyprland` | `default` | `Spaced-Hyprland` | [PNG](screenshots/619/hyprland.png) | [PNG](screenshots/619/4k/hyprland.png) |
| `hyprspaced` | `default` | `Spaced-HyprSpaced` | [PNG](screenshots/619/hyprspaced.png) | [PNG](screenshots/619/4k/hyprspaced.png) |
| `based-spaced` | `default` | `Spaced-Based` | [PNG](screenshots/619/based-spaced.png) | [PNG](screenshots/619/4k/based-spaced.png) |

## Arrangements

Sizes below are preferred logical pixels. Named menus are positioned against
the panel's monitor and bounded to the available monitor geometry. Application
and category areas scroll. Grids adapt their column count to the space GTK
allocates, up to the listed maximum.

| Layout | Size | Arrangement |
| --- | --- | --- |
| `win311` | 640 × 460 | Program Manager title, group tabs above raised application tiles, up to four columns, bottom search |
| `winxp` | 580 × 580 | User name above two columns; programs left, categories and Home/Documents/Pictures right, bottom search |
| `win7` | 560 × 600 | Narrower, taller two-column Start menu; programs left, categories and places right, bottom search |
| `win11` | 760 × 660 | Horizontally centered above the panel, top search, category strip, Favorites grid up to six columns, user and power controls below |
| `macos` | 900 × 640 | Centered application drawer, top search, up to six columns, categories beneath the grid |
| `ubuntu` | 960 × 680 | Centered application drawer, top search, categories left, up to six columns |
| `mint` | 740 × 560 | Favorites icon rail left, categories in the middle, application list right, bottom search |
| `android` | 480 × 700 | Centered portrait application drawer, up to four columns, category strip above, bottom search |
| `geoworks` | 460 × 520 | Express Menu title, raised application list, categories left, bottom search |

The macOS, Ubuntu and Android drawers initially select All Applications. Other
named layouts initially select Favorites, following the existing menu. Every
layout retains category selection and the Favorites category. Search Enter
launches the first match; Down from search focuses a result; Tab and arrow keys
move focus; Enter activates results; Menu or Shift+F10 opens application actions;
Escape closes the menu. Mint's rail also supports keyboard activation and
application context actions.

## Theme switcher ownership

The Spaced theme switcher should set the table's value alongside the GTK theme.
The menu itself does not guess a Spaced theme ID from GTK settings. This keeps
the legacy default intact for people outside Spaced and permits manual choices.

The issue also requires manual layout choices to survive theme switching.
Spaced should retain an explicit automatic/manual preference in its own theme
switcher state and write `layout` only in automatic mode. A single string key
cannot distinguish a manual choice from an identical automatically selected
value. No extra Brhysk setting was added. Provide a switcher action to resume
automatic selection and then write the current theme's mapped value. Do not
rewrite `window-type`, `search-position` or Favorites when applying this mapping.

## Verification and reproducible renders

The suite passes all **19 Meson tests**, including the nine existing tests and
ten layout tests (legacy default plus every named layout). Tests cover schema
default/range validation, layout construction, categories, Unicode and empty
search results, changing Favorites, desktop actions, launch activation,
keyboard navigation, search reset and Escape. The panel restart test also
switches through every named layout both closed and open, and verifies returning
to the original classic/dash selection. Mint checks include its initial rail,
pin changes and keyboard launch.

```sh
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
python3 tests/render-layouts-619.py \
  --overlays /media/rhy/data/spaced-127/overlays
```

The build needs the development dependencies listed in the README; the GUI
tests also need Xvfb, D-Bus, GLib schema tools and the existing test prerequisites.
Rendering additionally needs Python 3 and the Spaced overlay tree. No overlay
files are modified. The renderer fails if the catalog gains an unmapped theme.

On this host the MATE development/runtime dependencies were staged under
`/tmp/brhysk-619-deps/root`. The successful verification commands used these
environment overrides (Mesa avoids the host NVIDIA EGL driver under Xvfb;
the locale is required by the existing translation test):

```sh
export LD_LIBRARY_PATH=/tmp/brhysk-619-deps/root/usr/lib/x86_64-linux-gnu
export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
export LIBGL_ALWAYS_SOFTWARE=1
export LC_ALL=en_US.utf8
```

There are **34 open-menu renders**: all 17 themes on a 1920 × 1080 Xvfb screen
at scale 1, and on a 3840 × 2160 screen at scale 2. PNGs are cropped to the menu.
The renderer uses each theme's actual overlay GTK files, dark preference,
panel position and panel thickness. It uses twelve deterministic fixture apps,
safe launch markers and private settings, rather than the host's applications
or Favorites. The legacy renders use the unchanged classic defaults.

No images were viewed. Each render runs the layout behavior checks and measures
the search, category area, application viewport, first application, session
controls and Mint rail where present. Assertions check positive dimensions,
containment, ordering, grid/list arrangement and centered placement. PNG pixel
dimensions must agree with logical window dimensions and scale. Every PNG has
a `.png.json` geometry report and a `.log` test log. The
[manifest](screenshots/619/manifest.json) records theme names, layouts, scale,
panel settings, pixel dimensions and source GTK CSS SHA-256 hashes.

## Remaining Spaced release checks

The read-only Spaced tree was not changed. The separate Spaced integration work
still needs to pin this build, connect the theme switcher using the mapping and
manual-choice policy above, and check each theme in its real panel/VM session.

The wider issue asks for comparisons beside original-system screenshots and
opening-speed parity with 12.26.4. Original reference images and a runnable
12.26.4 baseline were not supplied, so neither comparison is claimed here.
The generated screenshots and numerical reports are ready for that review.
