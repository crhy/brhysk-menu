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

# GTK initialises fontconfig, which leaks its cache on shutdown under a
# headless X server; that third-party noise is not brhysk-menu's. Leak
# detection is verified separately against the backend code.
test_env = {'ASAN_OPTIONS': 'detect_leaks=0'}

# The end-to-end removal test drives real GTK dialogs, so it needs a display.
xvfb_run = find_program('xvfb-run', required: false)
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

# The theme setting is read through GtkSettings, which needs a display, and
# the menu schema is staged from the source file so the test never touches
# the user's dconf.
dark_theme_env = {'ASAN_OPTIONS': 'detect_leaks=0',
                  'BRISK_SCHEMA': join_paths(meson.source_root(), 'data',
                                             'com.solus-project.brisk-menu.gschema.xml')}
if xvfb_run.found()
    test(
        'dark-theme',
        xvfb_run,
        args: ['-a', dark_theme_test],
        env: dark_theme_env,
    )
else
    test(
        'dark-theme',
        dark_theme_test,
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