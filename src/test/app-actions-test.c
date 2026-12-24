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
#include "apps/app-actions.h"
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

        while (expected[i] != NULL) {
                g_assert_cmpstr(expected[i], ==, actual[i]);
                i++;
        }
        g_assert_cmpstr(actual[i], ==, NULL);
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
                "pkexec", "dnf", "-y", "remove", "firefox", NULL,
        };
        const gchar *const zypper[] = {
                "pkexec", "zypper", "-n", "remove", "firefox", NULL,
        };
        const gchar *const pacman[] = {
                "pkexec", "pacman", "-R", "--noconfirm", "firefox", NULL,
        };
        const gchar *const eopkg[] = {
                "pkexec", "eopkg", "-y", "remove", "firefox", NULL,
        };

        expect_argv(flatpak_user,
                    brisk_app_actions_removal_argv(BRISK_APP_OWNER_FLATPAK, "org.test.App",
                                                  "user", BRISK_PKG_APT));
        expect_argv(flatpak_system,
                    brisk_app_actions_removal_argv(BRISK_APP_OWNER_FLATPAK, "org.test.App",
                                                  "system", BRISK_PKG_APT));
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
}

static void test_updates_argv(void)
{
        const gchar *const flatpak[] = {
                "flatpak", "remote-ls", "user", "--updates", "--columns=application", NULL,
        };
        const gchar *const apt[] = { "apt", "list", "--upgradable", NULL };
        const gchar *const dnf[] = { "dnf", "check-update", "firefox", NULL };
        const gchar *const zypper[] = { "zypper", "-n", "list-updates", "firefox", NULL };
        const gchar *const pacman[] = { "pacman", "-Qu", NULL };
        const gchar *const eopkg[] = { "eopkg", "check-updates", NULL };

        expect_argv(flatpak,
                    brisk_app_actions_updates_argv(BRISK_APP_OWNER_FLATPAK, "org.test.App",
                                                  "user", BRISK_PKG_APT));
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

static void test_icon_override(void)
{
        autofree(gchar) *home = NULL;
        autofree(gchar) *src_dir = NULL;
        autofree(gchar) *src = NULL;
        autofree(gchar) *image = NULL;
        autofree(gchar) *override_path = NULL;
        autofree(gchar) *icon_path = NULL;
        autofree(BriskIconOverride) *override = NULL;
        autofree(GKeyFile) *kf = NULL;

        home = g_build_filename(g_get_tmp_dir(), "brhysk-icon-test", NULL);
        src_dir = g_build_filename(home, "src", "applications", "kde", NULL);
        src = g_build_filename(src_dir, "foo.desktop", NULL);
        image = g_build_filename(home, "icon.png", NULL);

        g_setenv("XDG_DATA_HOME", g_build_filename(home, ".local", "share", NULL), TRUE);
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
        g_assert_cmpstr(g_key_file_get_string(kf, "Desktop Entry", "Name[de]", NULL),
                        ==, "Foo DE");
        g_assert_cmpstr(g_key_file_get_string(kf, "Desktop Entry", "Comment", NULL),
                        ==, "A comment");
        g_assert_cmpstr(g_key_file_get_string(kf, "Desktop Action NewWindow", "Name", NULL),
                        ==, "New Window");
        g_assert_cmpstr(g_key_file_get_string(kf, "Desktop Entry", "Icon", NULL),
                        ==, icon_path);
}

static void test_custom_icon_detection(void)
{
        autofree(gchar) *home = NULL;
        autofree(gchar) *app_dir = NULL;
        autofree(gchar) *override_path = NULL;
        autofree(gchar) *src = NULL;
        autofree(gchar) *icon_line = NULL;

        home = g_build_filename(g_get_tmp_dir(), "brhysk-icon-test", NULL);
        app_dir = g_build_filename(g_get_user_data_dir(), "applications", NULL);
        override_path = g_build_filename(app_dir, "brhysk-custom-src.desktop", NULL);
        src = g_build_filename(g_get_tmp_dir(), "brhysk-custom-src.desktop", NULL);

        g_setenv("XDG_DATA_HOME", g_build_filename(home, ".local", "share", NULL), TRUE);
        g_setenv("HOME", home, TRUE);

        g_mkdir_with_parents(app_dir, 0755);
        write_file(src, "[Desktop Entry]\nName=Foo\nExec=/usr/bin/foo\n");

        icon_line = g_strdup_printf("Icon=%s/icons/spaced-custom/foo.png\n",
                                    g_get_user_data_dir());
        write_file(override_path,
                   g_strconcat("[Desktop Entry]\n"
                               "Name=Foo\n"
                               "Exec=/usr/bin/foo\n",
                               icon_line, NULL));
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
        gchar *tmp = NULL;
        gchar *bin = NULL;
        gchar *desktop = NULL;
        BriskAppOwner *owner = NULL;

        tmp = g_build_filename(g_get_tmp_dir(), "brhysk-owner-test", NULL);
        bin = g_build_filename(tmp, "bin", NULL);
        desktop = g_build_filename(tmp, "testapp.desktop", NULL);
        g_mkdir_with_parents(bin, 0755);

        write_file(desktop, "[Desktop Entry]\nName=Test\nExec=/usr/bin/testapp\n");

        /* dpkg-query stub: owns everything */
        write_file(g_build_filename(bin, "dpkg-query", NULL),
                   "#!/bin/sh\n"
                   "if [ \"$1\" = \"-S\" ]; then echo \"testpkg: $2\"; exit 0; fi\n"
                   "exit 1\n");
        write_file(g_build_filename(bin, "apt-get", NULL), "#!/bin/sh\nexit 0\n");
        chmod(g_build_filename(bin, "dpkg-query", NULL), 0755);
        chmod(g_build_filename(bin, "apt-get", NULL), 0755);

        g_setenv("PATH", bin, TRUE);

        owner = brisk_app_actions_find_owner(desktop);
        g_assert_cmpint(owner->kind, ==, BRISK_APP_OWNER_PACKAGE);
        g_assert_cmpint(owner->system, ==, BRISK_PKG_APT);
        g_assert_cmpstr(owner->id, ==, "testpkg");
        brisk_app_owner_free(owner);

        /* flatpak stub: installed for the user */
        write_file(g_build_filename(tmp, "flatpak-owner.desktop", NULL),
                   "[Desktop Entry]\n"
                   "Name=Test\n"
                   "Exec=/usr/bin/testapp\n"
                   "X-Flatpak=org.test.App\n");
        write_file(g_build_filename(bin, "flatpak", NULL), "#!/bin/sh\nexit 0\n");
        chmod(g_build_filename(bin, "flatpak", NULL), 0755);

        owner = brisk_app_actions_find_owner(g_build_filename(tmp, "flatpak-owner.desktop",
                                                               NULL));
        g_assert_cmpint(owner->kind, ==, BRISK_APP_OWNER_FLATPAK);
        g_assert_cmpstr(owner->id, ==, "org.test.App");
        g_assert_cmpstr(owner->scope, ==, "user");
        brisk_app_owner_free(owner);
}

int main(int argc, char **argv)
{
        g_test_init(&argc, &argv, NULL);

        g_test_add_func("/app-actions/desktop-id", test_desktop_id);
        g_test_add_func("/app-actions/parse-owner", test_parse_owner);
        g_test_add_func("/app-actions/removal-argv", test_removal_argv);
        g_test_add_func("/app-actions/updates-argv", test_updates_argv);
        g_test_add_func("/app-actions/output-has", test_output_has);
        g_test_add_func("/app-actions/simulated-removals", test_simulated_removals);
        g_test_add_func("/app-actions/icon-override", test_icon_override);
        g_test_add_func("/app-actions/custom-icon-detection", test_custom_icon_detection);
        g_test_add_func("/app-actions/owner-lookup-stubs", test_owner_lookup_stubs);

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