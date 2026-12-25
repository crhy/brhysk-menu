/*
 * This file is part of brisk-menu.
 *
 * Copyright © 2026 rhY Thornton and Spaced Linux contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#define _GNU_SOURCE

#include "util.h"

BRISK_BEGIN_PEDANTIC
#include "backend.h"
#include "apps/app-actions.h"
#include "apps/apps-backend.h"
#include "apps/apps-item.h"
#include <gio/gio.h>
#include <gtk/gtk.h>
#include <glib/gi18n.h>
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
BRISK_END_PEDANTIC

typedef gchar *gstrv;
DEF_AUTOFREE(gstrv, g_strfreev)
DEF_AUTOFREE(gchar, g_free)
DEF_AUTOFREE(GKeyFile, g_key_file_free)
DEF_AUTOFREE(BriskAppOwner, brisk_app_owner_free)
DEF_AUTOFREE(BriskIconOverride, brisk_app_icon_override_free)

static void expect_argv(const gchar *const *expected, gchar **actual)
{
        guint i = 0;

        g_assert_nonnull(actual);
        while (expected[i] != NULL) {
                g_assert_nonnull(actual[i]);
                g_assert_cmpstr(expected[i], ==, actual[i]);
                i++;
        }
        g_assert_cmpstr(actual[i], ==, NULL);
        g_strfreev(actual);
}

static void write_file(const gchar *path, const gchar *content)
{
        GError *error = NULL;

        if (!g_file_set_contents(path, content, -1, &error)) {
                g_error("Unable to write %s: %s", path, error->message);
        }
        g_clear_error(&error);
}

static void test_desktop_id(void)
{
        gchar *id = NULL;

        id = brisk_app_actions_desktop_id("/usr/share/applications/kde/foo.desktop");
        g_assert_cmpstr(id, ==, "kde-foo");
        g_free(id);

        id = brisk_app_actions_desktop_id("/usr/share/applications/firefox.desktop");
        g_assert_cmpstr(id, ==, "firefox");
        g_free(id);

        id = brisk_app_actions_desktop_id(
            "/home/x/.local/share/applications/org.gtk.Widgets.desktop");
        g_assert_cmpstr(id, ==, "org.gtk.Widgets");
        g_free(id);

        id = brisk_app_actions_desktop_id("/home/x/kde/foo.desktop");
        g_assert_cmpstr(id, ==, "foo");
        g_free(id);
}

static void test_parse_owner(void)
{
        gchar *pkg = NULL;

        /* dpkg-query -S */
        pkg = brisk_app_actions_parse_owner(BRISK_PKG_APT,
                                            "firefox-esr: /usr/bin/firefox-esr\n");
        g_assert_cmpstr(pkg, ==, "firefox-esr");
        g_free(pkg);

        /* Not owned: dpkg-query prints nothing on stdout */
        pkg = brisk_app_actions_parse_owner(BRISK_PKG_APT, "");
        g_assert_null(pkg);

        /* rpm -qf --queryformat=%{name} */
        pkg = brisk_app_actions_parse_owner(BRISK_PKG_RPM_DNF, "firefox\n");
        g_assert_cmpstr(pkg, ==, "firefox");
        g_free(pkg);

        /* pacman -Qo */
        pkg = brisk_app_actions_parse_owner(BRISK_PKG_PACMAN,
                                            "firefox 120.0-1 is owned by firefox 120.0-1\n");
        g_assert_cmpstr(pkg, ==, "firefox");
        g_free(pkg);

        pkg = brisk_app_actions_parse_owner(BRISK_PKG_PACMAN,
                                            "error: No package owns /usr/bin/lost\n");
        g_assert_null(pkg);

        /* eopkg list-who-owns */
        pkg = brisk_app_actions_parse_owner(BRISK_PKG_EOPKG, "firefox\n");
        g_assert_cmpstr(pkg, ==, "firefox");
        g_free(pkg);
}

static void test_removal_argv(void)
{
        const gchar *const flatpak_user[] = {
                "flatpak", "uninstall", "--user", "--noninteractive", "--delete-data", "--",
                "org.test.App", NULL,
        };
        const gchar *const flatpak_system[] = {
                "pkexec", "flatpak", "uninstall", "--system", "--noninteractive",
                "--delete-data", "--", "org.test.App", NULL,
        };
        const gchar *const apt[] = {
                "pkexec", "env", "DEBIAN_FRONTEND=noninteractive", "LC_ALL=C", "apt-get",
                "remove", "-y", "--", "firefox", NULL,
        };
        const gchar *const dnf[] = {
                "pkexec", "dnf", "-y", "remove", "--", "firefox", NULL,
        };
        const gchar *const zypper[] = {
                "pkexec", "zypper", "-n", "remove", "--", "firefox", NULL,
        };
        const gchar *const pacman[] = {
                "pkexec", "pacman", "-R", "--noconfirm", "--", "firefox", NULL,
        };
        const gchar *const eopkg[] = {
                "pkexec", "eopkg", "-y", "remove", "--", "firefox", NULL,
        };

        expect_argv(flatpak_user,
                    brisk_app_actions_removal_argv(BRISK_APP_OWNER_FLATPAK, "org.test.App",
                                                  "--user", BRISK_PKG_APT));
        expect_argv(flatpak_system,
                    brisk_app_actions_removal_argv(BRISK_APP_OWNER_FLATPAK, "org.test.App",
                                                  "--system", BRISK_PKG_APT));
        expect_argv(apt, brisk_app_actions_removal_argv(BRISK_APP_OWNER_PACKAGE, "firefox", NULL,
                                                        BRISK_PKG_APT));
        expect_argv(dnf, brisk_app_actions_removal_argv(BRISK_APP_OWNER_PACKAGE, "firefox", NULL,
                                                        BRISK_PKG_RPM_DNF));
        expect_argv(zypper, brisk_app_actions_removal_argv(BRISK_APP_OWNER_PACKAGE, "firefox",
                                                            NULL, BRISK_PKG_RPM_ZYPPER));
        expect_argv(pacman, brisk_app_actions_removal_argv(BRISK_APP_OWNER_PACKAGE, "firefox",
                                                            NULL, BRISK_PKG_PACMAN));
        expect_argv(eopkg, brisk_app_actions_removal_argv(BRISK_APP_OWNER_PACKAGE, "firefox",
                                                            NULL, BRISK_PKG_EOPKG));

        /* An id starting with a dash is refused everywhere */
        g_assert_null(brisk_app_actions_removal_argv(BRISK_APP_OWNER_PACKAGE, "-firefox", NULL,
                                                     BRISK_PKG_APT));
        g_assert_null(brisk_app_actions_removal_argv(BRISK_APP_OWNER_FLATPAK, "-org.App", "--user",
                                                     BRISK_PKG_APT));
}

static void test_updates_argv(void)
{
        const gchar *const flatpak[] = {
                "flatpak", "remote-ls", "--user", "--updates", "--columns=application", NULL,
        };
        const gchar *const apt[] = { "apt", "list", "--upgradable", NULL };
        const gchar *const dnf[] = { "dnf", "check-update", "--", "firefox", NULL };
        const gchar *const zypper[] = { "zypper", "-n", "list-updates", "--", "firefox", NULL };
        const gchar *const pacman[] = { "pacman", "-Qu", NULL };
        const gchar *const eopkg[] = { "eopkg", "check-updates", NULL };

        expect_argv(flatpak,
                    brisk_app_actions_updates_argv(BRISK_APP_OWNER_FLATPAK, "org.test.App",
                                                  "--user", BRISK_PKG_APT));
        expect_argv(apt, brisk_app_actions_updates_argv(BRISK_APP_OWNER_PACKAGE, "firefox", NULL,
                                                        BRISK_PKG_APT));
        expect_argv(dnf, brisk_app_actions_updates_argv(BRISK_APP_OWNER_PACKAGE, "firefox", NULL,
                                                        BRISK_PKG_RPM_DNF));
        expect_argv(zypper, brisk_app_actions_updates_argv(BRISK_APP_OWNER_PACKAGE, "firefox",
                                                            NULL, BRISK_PKG_RPM_ZYPPER));
        expect_argv(pacman, brisk_app_actions_updates_argv(BRISK_APP_OWNER_PACKAGE, "firefox",
                                                            NULL, BRISK_PKG_PACMAN));
        expect_argv(eopkg, brisk_app_actions_updates_argv(BRISK_APP_OWNER_PACKAGE, "firefox",
                                                            NULL, BRISK_PKG_EOPKG));
}

static void test_output_has(void)
{
        g_assert_true(brisk_app_actions_output_has(
            "libfoo/noble 1.2 all [upgradable from: 1.1]\n", "libfoo"));
        g_assert_false(brisk_app_actions_output_has(
            "libfoobar/noble 1.2 all [upgradable from: 1.1]\n", "libfoo"));
        g_assert_true(brisk_app_actions_output_has("firefox 120.0-1\n", "firefox"));
        g_assert_true(brisk_app_actions_output_has("v | libstdc++6 | package | 13\n",
                                                   "libstdc++6"));
        g_assert_false(brisk_app_actions_output_has("firefox 120.0-1\n", "fire"));
}

static void test_simulated_removals(void)
{
        const gchar *const output =
            "Reading package lists...\n"
            "Remv libfoo [2:1.0]\n"
            "Remv firefox [120.0-1]\n"
            "Conf firefox\n";
        gchar **extras = brisk_app_actions_simulated_removals(output, "firefox");

        g_assert_cmpstr(extras[0], ==, "libfoo");
        g_assert_cmpstr(extras[1], ==, NULL);
        g_strfreev(extras);
}

static void test_app_name_oddities(void)
{
        autofree(gchar) *home = NULL;
        autofree(gchar) *src = NULL;
        gchar *name = NULL;

        home = g_build_filename(g_get_tmp_dir(), "brhysk-name-test", NULL);
        src = g_build_filename(home, "odd.desktop", NULL);
        g_mkdir_with_parents(home, 0755);

        write_file(src,
                   "[Desktop Entry]\n"
                   "Name=Foo 'Bar' Baz\n"
                   "Exec=/usr/bin/foo bar\n");
        name = brisk_app_name(src, g_strdup("fallback"));
        g_assert_cmpstr(name, ==, "Foo 'Bar' Baz");
        g_free(name);

        /* A name with leading dashes survives as a name */
        write_file(src, "[Desktop Entry]\nName=-dash start\nExec=/usr/bin/x\n");
        name = brisk_app_name(src, g_strdup("fallback"));
        g_assert_cmpstr(name, ==, "-dash start");
        g_free(name);

        /* Spaces in the name */
        write_file(src, "[Desktop Entry]\nName=Two  Spaces\nExec=/usr/bin/x\n");
        name = brisk_app_name(src, g_strdup("fallback"));
        g_assert_cmpstr(name, ==, "Two  Spaces");
        g_free(name);

        /* Missing Name falls back */
        write_file(src, "[Desktop Entry]\nExec=/usr/bin/x\n");
        name = brisk_app_name(src, g_strdup("fallback"));
        g_assert_cmpstr(name, ==, "fallback");
        g_free(name);
}

static void test_failure_reason(void)
{
        gchar *reason = NULL;

        /* apt "E: " line wins over other lines */
        reason = brisk_failure_reason("Reading state...\nE: Broken packages\n", "");
        g_assert_cmpstr(reason, ==, "E: Broken packages");
        g_free(reason);

        /* Spaced Update's line comes first */
        reason = brisk_failure_reason("Spaced Update: helper exploded\nE: other\n", "");
        g_assert_cmpstr(reason, ==, "Spaced Update: helper exploded");
        g_free(reason);

        /* Several lines, no special marker: the last non-empty line */
        reason = brisk_failure_reason("one\ntwo\nthree\n", "");
        g_assert_cmpstr(reason, ==, "three");
        g_free(reason);

        /* stderr is walked too */
        reason = brisk_failure_reason("", "boom\n");
        g_assert_cmpstr(reason, ==, "boom");
        g_free(reason);

        /* Nothing at all */
        reason = brisk_failure_reason("", "");
        g_assert_nonnull(reason);
        g_free(reason);
}

static void test_icon_override(void)
{
        autofree(gchar) *home = NULL;
        autofree(gchar) *src_dir = NULL;
        autofree(gchar) *src = NULL;
        autofree(gchar) *image = NULL;
        autofree(gchar) *override_path = NULL;
        autofree(gchar) *icon_path = NULL;
        autofree(gchar) *xdg = NULL;
        autofree(BriskIconOverride) *override = NULL;
        autofree(GKeyFile) *kf = NULL;
        autofree(gchar) *val = NULL;

        home = g_build_filename(g_get_tmp_dir(), "brhysk-icon-test", NULL);
        src_dir = g_build_filename(home, "src", "applications", "kde", NULL);
        src = g_build_filename(src_dir, "foo.desktop", NULL);
        image = g_build_filename(home, "icon.png", NULL);

        xdg = g_build_filename(home, ".local", "share", NULL);
        g_setenv("XDG_DATA_HOME", xdg, TRUE);
        g_setenv("HOME", home, TRUE);

        g_mkdir_with_parents(src_dir, 0755);
        write_file(src,
                   "[Desktop Entry]\n"
                   "Type=Application\n"
                   "Name=Foo\n"
                   "Name[de]=Foo DE\n"
                   "Exec=/usr/bin/foo\n"
                   "Icon=old-icon\n"
                   "Comment=A comment\n"
                   "Actions=NewWindow;\n"
                   "\n"
                   "[Desktop Action NewWindow]\n"
                   "Name=New Window\n"
                   "Exec=/usr/bin/foo --new-window\n");
        write_file(image, "not really a png, but the copy does not care\n");

        override = brisk_app_actions_write_icon_override(src, image);
        g_assert_nonnull(override);

        /* Nested ID kept: kde/foo.desktop -> kde-foo.desktop */
        override_path = g_build_filename(g_get_user_data_dir(), "applications",
                                         "kde-foo.desktop", NULL);
        g_assert_cmpstr(override->override_path, ==, override_path);
        g_assert_true(g_file_test(override_path, G_FILE_TEST_IS_REGULAR));

        icon_path = g_build_filename(g_get_user_data_dir(), "icons", "brhysk-custom",
                                     "kde-foo.png", NULL);
        g_assert_cmpstr(override->icon_path, ==, icon_path);
        g_assert_true(g_file_test(icon_path, G_FILE_TEST_IS_REGULAR));

        kf = g_key_file_new();
        g_assert_true(g_key_file_load_from_file(kf, override_path,
                                                G_KEY_FILE_KEEP_COMMENTS |
                                                    G_KEY_FILE_KEEP_TRANSLATIONS,
                                                    NULL));
        /* Localised keys and Actions groups survive */
        val = g_key_file_get_string(kf, "Desktop Entry", "Name[de]", NULL);
        g_assert_cmpstr(val, ==, "Foo DE");
        g_clear_pointer(&val, g_free);
        val = g_key_file_get_string(kf, "Desktop Entry", "Comment", NULL);
        g_assert_cmpstr(val, ==, "A comment");
        g_clear_pointer(&val, g_free);
        val = g_key_file_get_string(kf, "Desktop Action NewWindow", "Name", NULL);
        g_assert_cmpstr(val, ==, "New Window");
        g_clear_pointer(&val, g_free);
        val = g_key_file_get_string(kf, "Desktop Entry", "Icon", NULL);
        g_assert_cmpstr(val, ==, icon_path);
}

static void test_custom_icon_detection(void)
{
        autofree(gchar) *home = NULL;
        autofree(gchar) *app_dir = NULL;
        autofree(gchar) *override_path = NULL;
        autofree(gchar) *src = NULL;
        autofree(gchar) *icon_line = NULL;
        autofree(gchar) *xdg = NULL;
        autofree(gchar) *contents = NULL;

        home = g_build_filename(g_get_tmp_dir(), "brhysk-custom-icon-test", NULL);
        app_dir = g_build_filename(g_get_user_data_dir(), "applications", NULL);
        override_path = g_build_filename(app_dir, "brhysk-custom-src.desktop", NULL);
        src = g_build_filename(g_get_tmp_dir(), "brhysk-custom-src.desktop", NULL);

        xdg = g_build_filename(home, ".local", "share", NULL);
        g_setenv("XDG_DATA_HOME", xdg, TRUE);
        g_setenv("HOME", home, TRUE);

        g_mkdir_with_parents(app_dir, 0755);
        write_file(src, "[Desktop Entry]\nName=Foo\nExec=/usr/bin/foo\n");

        icon_line = g_strdup_printf("Icon=%s/icons/spaced-custom/foo.png\n",
                                    g_get_user_data_dir());
        contents = g_strconcat("[Desktop Entry]\n"
                               "Name=Foo\n"
                               "Exec=/usr/bin/foo\n",
                               icon_line, NULL);
        write_file(override_path, contents);
        g_assert_true(brisk_app_actions_has_custom_icon(src));

        write_file(override_path,
                   "[Desktop Entry]\n"
                   "Name=Foo\n"
                   "Exec=/usr/bin/foo\n"
                   "Icon=/usr/share/pixmaps/foo.png\n");
        g_assert_false(brisk_app_actions_has_custom_icon(src));

        remove(override_path);
        g_assert_false(brisk_app_actions_has_custom_icon(src));
}

static void test_owner_lookup_stubs(void)
{
        autofree(gchar) *tmp = NULL;
        autofree(gchar) *bin = NULL;
        autofree(gchar) *desktop = NULL;
        autofree(gchar) *dpkg_query = NULL;
        autofree(gchar) *apt_get = NULL;
        autofree(gchar) *flatpak_desktop = NULL;
        autofree(gchar) *flatpak_bin = NULL;
        autofree(gchar) *flatpak_owner = NULL;
        BriskAppOwner *owner = NULL;

        tmp = g_build_filename(g_get_tmp_dir(), "brhysk-owner-test", NULL);
        bin = g_build_filename(tmp, "bin", NULL);
        desktop = g_build_filename(tmp, "testapp.desktop", NULL);
        dpkg_query = g_build_filename(bin, "dpkg-query", NULL);
        apt_get = g_build_filename(bin, "apt-get", NULL);
        flatpak_desktop = g_build_filename(tmp, "flatpak-owner.desktop", NULL);
        flatpak_bin = g_build_filename(bin, "flatpak", NULL);
        flatpak_owner = g_build_filename(tmp, "flatpak-owner.desktop", NULL);
        g_mkdir_with_parents(bin, 0755);

        write_file(desktop, "[Desktop Entry]\nName=Test\nExec=/usr/bin/testapp\n");

        /* dpkg-query stub: owns everything */
        write_file(dpkg_query,
                   "#!/bin/sh\n"
                   "if [ \"$1\" = \"-S\" ]; then echo \"testpkg: $2\"; exit 0; fi\n"
                   "exit 1\n");
        write_file(apt_get, "#!/bin/sh\nexit 0\n");
        chmod(dpkg_query, 0755);
        chmod(apt_get, 0755);

        g_setenv("PATH", bin, TRUE);

        owner = brisk_app_actions_find_owner(desktop);
        g_assert_cmpint(owner->kind, ==, BRISK_APP_OWNER_PACKAGE);
        g_assert_cmpint(owner->system, ==, BRISK_PKG_APT);
        g_assert_cmpstr(owner->id, ==, "testpkg");
        brisk_app_owner_free(owner);

        /* flatpak stub: installed for the user */
        write_file(flatpak_desktop,
                   "[Desktop Entry]\n"
                   "Name=Test\n"
                   "Exec=/usr/bin/testapp\n"
                   "X-Flatpak=org.test.App\n");
        write_file(flatpak_bin, "#!/bin/sh\nexit 0\n");
        chmod(flatpak_bin, 0755);

        owner = brisk_app_actions_find_owner(flatpak_owner);
        g_assert_cmpint(owner->kind, ==, BRISK_APP_OWNER_FLATPAK);
        g_assert_cmpstr(owner->id, ==, "org.test.App");
        g_assert_cmpstr(owner->scope, ==, "--user");
        brisk_app_owner_free(owner);
}

/* ------------------------------------------------------------------ *
 * End-to-end removal with stub programs in PATH, dialogs under Xvfb
 * ------------------------------------------------------------------ */

typedef struct {
        gchar *marker;
        gboolean ran;
        guint ticks;
        GMainLoop *loop;
} BriskE2E;

static gboolean brisk_e2e_tick(gpointer user_data)
{
        BriskE2E *e = user_data;
        GList *tops = NULL;

        if (!e->ran && g_file_test(e->marker, G_FILE_TEST_EXISTS)) {
                e->ran = TRUE;
        }
        /* Dismiss whatever dialog is up (confirm, info or error) */
        tops = gtk_window_list_toplevels();
        for (GList *l = tops; l; l = l->next) {
                if (GTK_IS_DIALOG(l->data)) {
                        gtk_dialog_response(GTK_DIALOG(l->data), GTK_RESPONSE_OK);
                }
        }
        g_list_free(tops);

        if (e->ran && ++e->ticks > 6) {
                g_main_loop_quit(e->loop);
                return G_SOURCE_REMOVE;
        }
        return G_SOURCE_CONTINUE;
}

static void run_removal_e2e(const gchar *bin, const gchar *desktop, const gchar *marker,
                            const gchar *pkexec_body)
{
        autofree(gchar) *pkexec = g_build_filename(bin, "pkexec", NULL);
        GMainLoop *loop = NULL;
        BriskE2E e = { 0 };

        write_file(pkexec, pkexec_body);
        chmod(pkexec, 0755);
        remove(marker);
        e.marker = (gchar *)marker;

        brisk_app_actions_run(BRISK_APP_ACTION_UNINSTALL, desktop);

        loop = g_main_loop_new(NULL, FALSE);
        e.loop = loop;
        g_timeout_add(30, brisk_e2e_tick, &e);
        g_main_loop_run(loop);
        g_main_loop_unref(loop);

        g_assert_true(e.ran);
}

static void test_removal_e2e(void)
{
        autofree(gchar) *tmp = NULL;
        autofree(gchar) *bin = NULL;
        autofree(gchar) *desktop = NULL;
        autofree(gchar) *marker = NULL;
        autofree(gchar) *dpkg_query = NULL;
        autofree(gchar) *apt_get = NULL;
        const gchar *path = NULL;

        tmp = g_build_filename(g_get_tmp_dir(), "brhysk-e2e-test", NULL);
        bin = g_build_filename(tmp, "bin", NULL);
        desktop = g_build_filename(tmp, "app.desktop", NULL);
        marker = g_build_filename(tmp, "ran.marker", NULL);
        dpkg_query = g_build_filename(bin, "dpkg-query", NULL);
        apt_get = g_build_filename(bin, "apt-get", NULL);
        g_mkdir_with_parents(bin, 0755);

        write_file(desktop,
                   "[Desktop Entry]\n"
                   "Name=Test App\n"
                   "Exec=/usr/bin/testapp\n");

        /* The stub folder is the ONLY entry in PATH; abort if it is not */
        g_setenv("PATH", bin, TRUE);
        path = g_getenv("PATH");
        g_assert_cmpstr(path, ==, bin);
        g_setenv("MARKER", marker, TRUE);

        write_file(dpkg_query,
                   "#!/bin/sh\n"
                   "if [ \"$1\" = \"-S\" ]; then echo \"testpkg: $2\"; exit 0; fi\n"
                   "exit 1\n");
        write_file(apt_get, "#!/bin/sh\nexit 0\n");
        chmod(dpkg_query, 0755);
        chmod(apt_get, 0755);

        /* Success: pkexec exits 0, "testpkg was removed." dialog */
        run_removal_e2e(bin, desktop, marker,
                        "#!/bin/sh\n/bin/touch \"$MARKER\"\nexit 0\n");

        /* Refused password: pkexec exits 126, silent */
        g_setenv("MARKER", marker, TRUE);
        run_removal_e2e(bin, desktop, marker,
                        "#!/bin/sh\n/bin/touch \"$MARKER\"\nexit 126\n");

        /* Failure: pkexec exits 1 with an apt-style error on stderr */
        run_removal_e2e(bin, desktop, marker,
                        "#!/bin/sh\n/bin/touch \"$MARKER\"\necho 'E: Unmountable' 1>&2\nexit 1\n");
}

static void drain_main_loop(guint rounds)
{
        for (guint i = 0; i < rounds; i++) {
                while (g_main_context_pending(NULL)) {
                        g_main_context_iteration(NULL, FALSE);
                }
                g_usleep(5000);
        }
}

static void test_menu_owner_leak(void)
{
        autofree(gchar) *home = NULL;
        autofree(gchar) *app_dir = NULL;
        autofree(gchar) *desktop = NULL;
        autofree(gchar) *xdg = NULL;
        GDesktopAppInfo *info = NULL;
        BriskAppsBackend *backend = NULL;

        home = g_strdup_printf("/tmp/brisk-owner-leak-%d", (int)getpid());
        app_dir = g_build_filename(home, ".local", "share", "applications", NULL);
        g_mkdir_with_parents(app_dir, 0755);

        desktop = g_build_filename(app_dir, "leak-test.desktop", NULL);
        write_file(desktop,
                   "[Desktop Entry]\n"
                   "Type=Application\n"
                   "Name=Leak Test\n"
                   "Exec=/bin/true\n");

        g_setenv("HOME", home, TRUE);
        xdg = g_build_filename(home, ".local", "share", NULL);
        g_setenv("XDG_DATA_HOME", xdg, TRUE);

        info = g_desktop_app_info_new_from_filename(desktop);
        g_assert_nonnull(info);

        backend = g_object_new(BRISK_TYPE_APPS_BACKEND, NULL);

        for (int i = 0; i < 50; i++) {
                BriskItem *item = brisk_apps_item_new(info, NULL);
                GSimpleActionGroup *group = g_simple_action_group_new();
                GMenu *menu = brisk_backend_get_item_actions(BRISK_BACKEND(backend),
                                                             item, G_ACTION_GROUP(group));

                if (i % 2 == 0) {
                        brisk_apps_backend_cancel_pending_owner(G_ACTION_GROUP(group));
                }
                drain_main_loop(10);

                g_object_unref(menu);
                g_object_unref(group);
                g_object_unref(item);
        }

        g_object_unref(backend);
        g_object_unref(info);

        /* Clean up */
        {
                autofree(gchar) *cmd = g_strdup_printf("rm -rf '%s'", home);
                g_setenv("PATH", "/usr/bin:/bin", TRUE);
                (void)system(cmd);
        }
}

int main(int argc, char **argv)
{
        g_test_init(&argc, &argv, NULL);
        gtk_init(&argc, &argv);

        g_test_add_func("/app-actions/desktop-id", test_desktop_id);
        g_test_add_func("/app-actions/parse-owner", test_parse_owner);
        g_test_add_func("/app-actions/removal-argv", test_removal_argv);
        g_test_add_func("/app-actions/updates-argv", test_updates_argv);
        g_test_add_func("/app-actions/output-has", test_output_has);
        g_test_add_func("/app-actions/simulated-removals", test_simulated_removals);
        g_test_add_func("/app-actions/app-name", test_app_name_oddities);
        g_test_add_func("/app-actions/failure-reason", test_failure_reason);
        g_test_add_func("/app-actions/icon-override", test_icon_override);
        g_test_add_func("/app-actions/custom-icon-detection", test_custom_icon_detection);
        g_test_add_func("/app-actions/owner-lookup-stubs", test_owner_lookup_stubs);
        g_test_add_func("/app-actions/removal-e2e", test_removal_e2e);
        g_test_add_func("/app-actions/menu-owner-leak", test_menu_owner_leak);

        return g_test_run();
}

/*
 * Editor modelines  -  https://www.wireshark.org/tools/modelines.html
 *
 * Local variables:
 * c-basic-offset: 8
 * tab-width: 8
 * indent-tabs-mode: nil
 * End:
 *
 * vi: set shiftwidth=8 tabstop=8 expandtab:
 * :indentSize=8:tabSize=8:noTabs=true:
 */