app_actions_test = executable(
    'app-actions-test',
    sources: [
        'app-actions-test.c',
    ],
    dependencies: [
        link_libbackend,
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