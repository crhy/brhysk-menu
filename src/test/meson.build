app_actions_test = executable(
    'app-actions-test',
    sources: [
        'app-actions-test.c',
    ],
    dependencies: [
        link_libbackend,
    ],
)

window_test = executable(
    'window-test',
    sources: [
        'window-test.c',
    ],
    dependencies: [
        link_libfrontend,
    ],
)

dark_theme_test = executable(
    'dark-theme-test',
    sources: [
        'dark-theme-test.c',
    ],
    dependencies: [
        link_libfrontend,
    ],
)

apps_dir_test = executable(
    'apps-dir-test',
    sources: [
        'apps-dir-test.c',
    ],
    dependencies: [
        link_libbackend,
    ],
)

monitor_test = executable(
    'monitor-test',
    sources: [
        'monitor-test.c',
    ],
    dependencies: [
        link_libfrontend,
        link_libresources,
    ],
)

# The applet survives a panel restart: the screen connection of a destroyed
# applet is dropped, so a geometry change only re-places the live menu. The
# applet source is compiled into the test, mirroring the applet executable.
restart_test = executable(
    'restart-test',
    sources: [
        '../mate-applet/applet.c',
        'restart-test.c',
    ],
    dependencies: [
        link_libbackend,
        link_libfrontend,
        link_libresources,
        dep_mate_applet,
        dep_notify,
    ],
    include_directories: [
        config_h_dir,
    ],
)

# Leak detection on: G_SLICE=always-malloc forces g_malloc through the system
# allocator so ASAN sees every allocation. The suppression file names only
# third-party libraries (fontconfig, pango, GTK), never our functions.
leak_supp = meson.current_source_dir() / 'leak.supp'
test_env = {
    'ASAN_OPTIONS': 'detect_leaks=1',
    'LSAN_OPTIONS': 'suppressions=' + leak_supp,
    'G_SLICE': 'always-malloc',
    'G_DEBUG': 'gc-friendly',
}

# The end-to-end removal test drives real GTK dialogs, so it needs a display.
# Every GUI test runs in a private Xvfb with a hermetic environment (fixed
# screen size, own HOME and XDG_RUNTIME_DIR, Adwaita theme) through
# tests/under-xvfb.sh, so the result does not depend on the host.
xvfb_run = find_program('xvfb-run', required: false)
dbus_run_session = find_program('dbus-run-session', required: false)
under_xvfb = find_program('under-xvfb.sh',
                          dirs: [meson.project_source_root() / 'tests'],
                          required: true)
if xvfb_run.found()
    test(
        'app-actions',
        under_xvfb,
        args: ['--', app_actions_test],
        env: test_env,
    )
else
    test(
        'app-actions',
        app_actions_test,
        env: test_env,
    )
endif

# The scroller measures itself before GTK realizes its window; needs a display.
if xvfb_run.found()
    test(
        'window-critical',
        under_xvfb,
        args: ['--', window_test],
        env: test_env,
    )
else
    test(
        'window-critical',
        window_test,
        env: test_env,
    )
endif

# The theme setting is read through GtkSettings, which needs a display and a
# dbus session (for dconf write in the upgrade test). The menu schema is
# staged from the source file so the test never touches the user's dconf.
dark_theme_env = {
    'ASAN_OPTIONS': 'detect_leaks=1',
    'LSAN_OPTIONS': 'suppressions=' + leak_supp,
    'G_SLICE': 'always-malloc',
    'G_DEBUG': 'gc-friendly',
    'BRISK_SCHEMA': join_paths(meson.source_root(), 'data',
                               'com.solus-project.brisk-menu.gschema.xml'),
}
test(
    'dark-theme',
    under_xvfb,
    args: ['--dbus', '--', dark_theme_test],
    env: dark_theme_env,
)

# The backend watches directories through inotify alone, so no display is needed.
test(
    'apps-dir',
    apps_dir_test,
    env: test_env,
)

# The menu re-places itself on a resolution change, which needs a display and
# xrandr to actually change the screen size.
if xvfb_run.found()
    test(
        'monitor',
        under_xvfb,
        args: ['--', monitor_test],
        env: dark_theme_env,
    )
else
    test(
        'monitor',
        monitor_test,
        env: dark_theme_env,
    )
endif

# A panel restart destroys and re-creates the applet; the menu must survive and
# the screen signal of the destroyed applet must not fire. The applet embeds on
# the session bus, so it needs a display and a private bus.
test(
    'restart',
    under_xvfb,
    args: ['--dbus', '--', restart_test],
    env: dark_theme_env,
)

# The menu's English text says Favorites; the built catalogs must answer
# Favorites in en_US, Favourites in en_GB and Favoriten in German. gettext
# caches per process, so the test forks one child per language. The .mo files
# are where i18n.gettext in the translations subproject puts them.
favorites_text_test = executable(
    'favorites-text',
    sources: [
        'favorites-text.c',
    ],
    dependencies: [
        dep_gio_unix,
    ],
    include_directories: [
        config_h_dir,
    ],
)

test(
    'favorites-text',
    favorites_text_test,
    args: [join_paths(meson.build_root(), 'subprojects', 'translations')],
)

# Every .po file must pass msgfmt --check.
po_check = find_program('po-check.sh',
                        dirs: [meson.project_source_root() / 'tests'],
                        required: true)

test(
    'po-check',
    po_check,
    args: [join_paths(meson.source_root(), 'subprojects', 'translations')],
)

category_test = executable('category-test', 'category-test.c', dependencies: [link_libfrontend])
test('categories', under_xvfb,
     args: ['--', meson.project_source_root() / 'tests/category-menu.sh', category_test],
     env: dark_theme_env, timeout: 10)

layout_test = executable('layout-test', 'layout-test.c',
                        dependencies: [link_libfrontend, link_libresources])
layout_switch_test = executable('layout-switch-test', 'layout-switch-test.c',
                        dependencies: [link_libfrontend, link_libresources])
test('layout-switch', under_xvfb,
     args: ['--dbus', '--', meson.project_source_root() / 'tests/layout-menu.sh', layout_switch_test],
     env: dark_theme_env, timeout: 60)

foreach layout : ['default', 'win311', 'winxp', 'win7', 'win11', 'macos', 'ubuntu', 'mint', 'android', 'geoworks']
    test('layout-' + layout, under_xvfb,
         args: ['--dbus', '--', meson.project_source_root() / 'tests/layout-menu.sh', layout_test, layout],
         env: dark_theme_env, timeout: 30)
endforeach
