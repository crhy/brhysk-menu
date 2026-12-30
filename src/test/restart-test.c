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
#include "../mate-applet/applet.h"
#include "../frontend/menu-private.h"
#include "brisk-resources.h"
#include <gio/gio.h>
#include <gtk/gtk.h>
#include <stdio.h>
#include <unistd.h>
BRISK_END_PEDANTIC

DEF_AUTOFREE(GDBusConnection, g_object_unref)

extern guint brisk_menu_applet_monitors_fired;

/* Run the main context so the applet's idle startup and signal delivery land. */
static void pump(int ms)
{
        gint64 end = g_get_monotonic_time() + (gint64) ms * 1000;

        while (g_get_monotonic_time() < end) {
                while (g_main_context_pending(NULL)) {
                        g_main_context_iteration(NULL, FALSE);
                }
                g_usleep(1000);
        }
}

/* Stage the menu schema so g_settings_new finds the applet's keys. */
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
        if (src == NULL) {
                fprintf(stderr, "FAIL: BRISK_SCHEMA not set\n");
                exit(1);
        }

        dir = g_strdup_printf("/tmp/brisk-restart-test-XXXXXX");
        if (mkdtemp(dir) == NULL) {
                fprintf(stderr, "FAIL: cannot create a staging directory\n");
                exit(1);
        }

        dst = g_strconcat(dir, "/com.solus-project.brisk-menu.gschema.xml", NULL);
        if (!g_file_get_contents(src, &contents, &length, NULL)) {
                fprintf(stderr, "FAIL: cannot read the schema\n");
                exit(1);
        }
        if (!g_file_set_contents(dst, contents, (gssize)length, NULL)) {
                fprintf(stderr, "FAIL: cannot stage the schema\n");
                exit(1);
        }

        argv[1] = dir;
        if (!g_spawn_sync(NULL, argv, NULL,
                          (GSpawnFlags)(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL), NULL,
                          NULL, NULL, &spawn_err, &status, NULL) ||
            status != 0) {
                fprintf(stderr, "FAIL: glib-compile-schemas failed (status=%d)\n", status);
                exit(1);
        }

        sys_dirs = g_strdup(g_getenv("GSETTINGS_SCHEMA_DIR") ? g_getenv("GSETTINGS_SCHEMA_DIR") : "");
        schema_dirs = g_strconcat(dir, ":", sys_dirs, NULL);
        g_setenv("GSETTINGS_SCHEMA_DIR", schema_dirs, TRUE);
}

int main(int argc, char **argv)
{
        BriskMenuApplet *first = NULL;
        BriskMenuApplet *second = NULL;
        GdkScreen *screen = NULL;
        autofree(GDBusConnection) *connection = NULL;

        g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
        gtk_init(&argc, &argv);
        /* The applet's classic window loads its CSS from the menu's
         * GResource; register it or the import fails. */
        brisk_resources_register_resource();
        stage_schema();

        /* The applet embeds itself on the session bus when constructed, so it
         * needs a connection, exactly as the factory provides one. */
        connection = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
        if (connection == NULL) {
                fprintf(stderr, "FAIL: no session bus\n");
                return 1;
        }

        /* First applet on the panel. */
        first = g_object_new(brisk_menu_applet_get_type(), "connection", connection, "id", "brisk_a",
                             NULL);
        pump(400);
        if (first->menu == NULL) {
                fprintf(stderr, "FAIL: first applet has no menu after startup\n");
                return 1;
        }

        /* The theme switcher's one setting replaces the view immediately.
         * Named layouts override window-type without rewriting its value. */
        const gchar *layouts[] = {"win311", "winxp", "win7", "win11", "macos",
                                  "ubuntu", "mint", "android", "geoworks"};
        for (guint i = 0; i < G_N_ELEMENTS(layouts); i++) {
                g_settings_set_string(first->settings, "layout", layouts[i]);
                pump(60);
                g_assert_cmpstr(brisk_menu_window_get_id(BRISK_MENU_WINDOW(first->menu)), ==, layouts[i]);
                g_assert_false(gtk_widget_get_visible(first->menu));
        }
        g_settings_set_string(first->settings, "window-type", "dash");
        pump(60);
        g_assert_cmpstr(brisk_menu_window_get_id(BRISK_MENU_WINDOW(first->menu)), ==, "geoworks");
        g_settings_set_string(first->settings, "layout", "default");
        pump(60);
        g_assert_cmpstr(brisk_menu_window_get_id(BRISK_MENU_WINDOW(first->menu)), ==, "dash");
        g_settings_set_string(first->settings, "window-type", "classic");
        pump(60);
        g_assert_cmpstr(brisk_menu_window_get_id(BRISK_MENU_WINDOW(first->menu)), ==, "classic");

        /* Also replace an open popup, without leaving the toggle or keyboard
         * grab attached to the destroyed view. */
        gtk_widget_show_all(gtk_widget_get_toplevel(GTK_WIDGET(first)));
        pump(60);
        gtk_widget_show(first->menu);
        pump(60);
        for (guint i = 0; i < G_N_ELEMENTS(layouts); i++) {
                g_settings_set_string(first->settings, "layout", layouts[i]);
                pump(60);
                g_assert_cmpstr(brisk_menu_window_get_id(BRISK_MENU_WINDOW(first->menu)), ==, layouts[i]);
                g_assert_true(gtk_widget_get_visible(first->menu));
                g_assert_true(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(first->toggle)));
        }
        gtk_widget_hide(first->menu);
        g_settings_set_string(first->settings, "layout", "default");
        pump(60);

        /* Panel restart: the first applet is destroyed, its menu torn down. */
        gtk_widget_destroy(GTK_WIDGET(first));

        /* mate-panel re-activates a fresh applet. */
        second = g_object_new(brisk_menu_applet_get_type(), "connection", connection, "id", "brisk_b",
                              NULL);
        pump(400);
        if (second->menu == NULL) {
                fprintf(stderr, "FAIL: restarted applet has no menu\n");
                return 1;
        }

        /* A geometry change fires monitors-changed. The destroyed applet's
         * screen connection must be gone, so only the live applet re-places. */
        brisk_menu_applet_monitors_fired = 0;
        screen = gtk_widget_get_screen(GTK_WIDGET(second));
        g_signal_emit_by_name(screen, "monitors-changed");
        pump(300);

        fprintf(stderr, "diag: fired=%u\n", brisk_menu_applet_monitors_fired);

        if (brisk_menu_applet_monitors_fired != 1) {
                fprintf(stderr, "FAIL: monitors-changed fired %u times, expected 1 "
                                "(a destroyed applet left a stale handler)\n",
                        brisk_menu_applet_monitors_fired);
                return 1;
        }

        gtk_widget_destroy(GTK_WIDGET(second));
        return 0;
}
