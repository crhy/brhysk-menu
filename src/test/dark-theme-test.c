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
#include "menu-private.h"
#include <errno.h>
#include <gio/gio.h>
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
BRISK_END_PEDANTIC

DEF_AUTOFREE(GSettings, g_object_unref)

static void fail_if(gboolean bad, const gchar *what)
{
        if (bad) {
                fprintf(stderr, "FAIL: %s\n", what);
                exit(1);
        }
}

static void stage_schema(void)
{
        autofree(gchar) *src = NULL;
        autofree(gchar) *dir = NULL;
        autofree(gchar) *dst = NULL;
        autofree(gchar) *schema_dirs = NULL;
        autofree(gchar) *contents = NULL;
        autofree(gchar) *sys_dirs = NULL;
        autofree(gchar) *spawn_err = NULL;
        gsize length = 0;
        gchar *argv[] = { "glib-compile-schemas", NULL, NULL };
        gint status = 0;

        src = g_strdup(g_getenv("BRISK_SCHEMA"));
        fail_if(src == NULL, "BRISK_SCHEMA not set");

        dir = g_strdup_printf("/tmp/brisk-dark-theme-test-XXXXXX");
        fail_if(mkdtemp(dir) == NULL, "cannot create a staging directory");

        dst = g_strconcat(dir, "/com.solus-project.brisk-menu.gschema.xml", NULL);
        fail_if(!g_file_get_contents(src, &contents, &length, NULL), "cannot read the schema");
        fail_if(!g_file_set_contents(dst, contents, (gssize)length, NULL),
                "cannot stage the schema");

        argv[1] = dir;
        if (!g_spawn_sync(NULL, argv, NULL,
                          (GSpawnFlags)(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL), NULL,
                          NULL, NULL, &spawn_err, &status, NULL) || status != 0) {
                fprintf(stderr, "glib-compile-schemas failed (status=%d, errno=%d): %s\n", status,
                        errno, spawn_err ? spawn_err : "?");
                exit(1);
        }

        sys_dirs = g_strdup(g_getenv("GSETTINGS_SCHEMA_DIR") ? g_getenv("GSETTINGS_SCHEMA_DIR") : "");
        schema_dirs = g_strconcat(dir, ":", sys_dirs, NULL);
        g_setenv("GSETTINGS_SCHEMA_DIR", schema_dirs, TRUE);
}

int main(int argc, char **argv)
{
        GSettings *settings = NULL;
        GtkSettings *gtk_settings = NULL;
        gboolean dark = FALSE;

        gtk_init(&argc, &argv);
        stage_schema();

        settings = g_settings_new("com.solus-project.brisk-menu");
        gtk_settings = gtk_settings_get_default();

        /* "auto" follows the GTK theme's dark setting */
        fail_if(!g_settings_set_string(settings, "dark-theme", "auto"), "cannot set auto");
        g_object_set(gtk_settings, "gtk-application-prefer-dark-theme", TRUE, NULL);
        dark = brisk_menu_dark_theme_is_dark(settings);
        fail_if(!dark, "auto with a dark GTK theme must be dark");

        g_object_set(gtk_settings, "gtk-application-prefer-dark-theme", FALSE, NULL);
        dark = brisk_menu_dark_theme_is_dark(settings);
        fail_if(dark, "auto with a light GTK theme must be light");

        /* An explicit setting keeps working, unchanged */
        fail_if(!g_settings_set_string(settings, "dark-theme", "false"), "cannot set false");
        g_object_set(gtk_settings, "gtk-application-prefer-dark-theme", TRUE, NULL);
        dark = brisk_menu_dark_theme_is_dark(settings);
        fail_if(dark, "false must stay light on a dark GTK theme");

        fail_if(!g_settings_set_string(settings, "dark-theme", "true"), "cannot set true");
        g_object_set(gtk_settings, "gtk-application-prefer-dark-theme", FALSE, NULL);
        dark = brisk_menu_dark_theme_is_dark(settings);
        fail_if(!dark, "true must stay dark on a light GTK theme");

        /* Upgrade from the old boolean schema: GSettings coerces a stored
         * boolean to the string the new schema expects. Write the strings
         * that the coercion produces and verify the code handles them. */
        fail_if(!g_settings_set_string(settings, "dark-theme", "true"), "cannot set true for upgrade");
        g_object_set(gtk_settings, "gtk-application-prefer-dark-theme", FALSE, NULL);
        dark = brisk_menu_dark_theme_is_dark(settings);
        fail_if(!dark, "upgraded boolean true must stay dark");

        fail_if(!g_settings_set_string(settings, "dark-theme", "false"), "cannot set false for upgrade");
        g_object_set(gtk_settings, "gtk-application-prefer-dark-theme", TRUE, NULL);
        dark = brisk_menu_dark_theme_is_dark(settings);
        fail_if(dark, "upgraded boolean false must stay light");

        g_object_unref(settings);
        return 0;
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