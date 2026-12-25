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
#include "brisk-resources.h"
#include "dash/dash-window.h"
#include "menu-window.h"
#include <gtk/gtk.h>
#include <stdio.h>
#include <unistd.h>
BRISK_END_PEDANTIC

/* Run the main context for a while so map, resize and monitors-changed
 * events are delivered. */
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

/* What the applet's monitors-changed handler does: re-place the open menu. */
static gint mon_fires = 0;

static void monitors_changed_cb(__brisk_unused__ GdkScreen *screen, gpointer v)
{
        mon_fires++;
        brisk_menu_window_update_screen_position(BRISK_MENU_WINDOW(v));
}

/* Stage the menu schema so g_settings_new finds the dark-theme key. */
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

        dir = g_strdup_printf("/tmp/brisk-monitor-test-XXXXXX");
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

static gint dash_width(BriskMenuWindow *dash)
{
        GdkWindow *w = gtk_widget_get_window(GTK_WIDGET(dash));
        gint x = 0, y = 0, width = 0, height = 0;

        if (w == NULL) {
                return -1;
        }
        gdk_window_get_geometry(w, &x, &y, &width, &height);
        return width;
}

int main(int argc, char **argv)
{
        GtkWidget *panel = NULL;
        BriskMenuWindow *dash = NULL;
        GdkScreen *screen = NULL;
        gint before = 0, after = 0;

        gtk_init(&argc, &argv);
        /* The dash window loads its CSS from the menu's GResource; register
         * it or the import fails. */
        brisk_resources_register_resource();
        stage_schema();

        /*
         * A left panel strip. The dash sizes itself from the monitor geometry
         * minus the panel allocation, so widening the panel shrinks the menu -
         * the same re-fit a resolution change triggers through the applet's
         * monitors-changed handler.
         */
        panel = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_default_size(GTK_WINDOW(panel), 30, 1024);
        gtk_window_move(GTK_WINDOW(panel), 0, 0);
        gtk_widget_show(panel);

        dash = brisk_dash_window_new(panel);
        brisk_menu_window_set_parent_position(dash, GTK_POS_LEFT);
        gtk_widget_show(GTK_WIDGET(dash));

        pump(300);
        brisk_menu_window_update_screen_position(dash);
        pump(300);

        before = dash_width(dash);

        screen = gtk_widget_get_screen(panel);
        g_signal_connect(screen, "monitors-changed", G_CALLBACK(monitors_changed_cb), dash);

        /* Widen the panel: the open menu must re-fit to the new geometry */
        gtk_window_resize(GTK_WINDOW(panel), 280, 1024);
        pump(300);
        brisk_menu_window_update_screen_position(dash);
        pump(300);

        after = dash_width(dash);

        fprintf(stderr, "diag: fires=%d before=%d after=%d\n", mon_fires, before, after);

        if (before != 1250) {
                fprintf(stderr, "FAIL: initial width %d, expected 1250\n", before);
                return 1;
        }
        if (after != 1000) {
                fprintf(stderr, "FAIL: width after geometry change %d, expected 1000\n", after);
                return 1;
        }

        g_object_unref(dash);
        gtk_widget_destroy(panel);
        return 0;
}