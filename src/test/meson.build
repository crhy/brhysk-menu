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
xvfb_run = find_program('xvfb-run', required: false)
dbus_run_session = find_program('dbus-run-session', required: false)
if xvfb_run.found()
    test(
        'app-actions',
        xvfb_run,
        args: ['-a', app_actions_test],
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
        xvfb_run,
        args: ['-a', window_test],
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
if xvfb_run.found() and dbus_run_session.found()
    test(
        'dark-theme',
        dbus_run_session,
        args: ['--', xvfb_run, '-a', dark_theme_test],
        env: dark_theme_env,
    )
else
    test(
        'dark-theme',
        xvfb_run,
        args: ['-a', dark_theme_test],
        env: dark_theme_env,
    )
endif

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
        xvfb_run,
        args: ['-a', monitor_test],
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
if xvfb_run.found() and dbus_run_session.found()
    test(
        'restart',
        dbus_run_session,
        args: ['--', xvfb_run, '-a', restart_test],
        env: dark_theme_env,
    )
else
    test(
        'restart',
        restart_test,
        env: dark_theme_env,
    )
endif