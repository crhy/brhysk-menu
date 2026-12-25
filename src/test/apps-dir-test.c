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
#include "apps/apps-backend.h"
#include "backend.h"
#include "item.h"
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
BRISK_END_PEDANTIC

static double now_s(void)
{
        static struct timespec start;
        struct timespec cur;

        if (start.tv_sec == 0 && start.tv_nsec == 0) {
                clock_gettime(CLOCK_MONOTONIC, &start);
        }
        clock_gettime(CLOCK_MONOTONIC, &cur);
        return (double)(cur.tv_sec - start.tv_sec) + (double)(cur.tv_nsec - start.tv_nsec) / 1e9;
}

DEF_AUTOFREE(gchar, g_free)
DEF_AUTOFREE(GError, g_error_free)
DEF_AUTOFREE(GFile, g_object_unref)

typedef struct {
        gboolean found;
        GMainLoop *loop;
        gchar *apps_dir;
} AppState;

static void item_added_cb(__brisk_unused__ BriskBackend *backend, BriskItem *item, AppState *state)
{
        printf("[%.1fs] item: %s\n", now_s(), brisk_item_get_id(item));
        if (g_strcmp0(brisk_item_get_id(item), "brisk-test-spaced-app.desktop") == 0) {
                state->found = TRUE;
                g_object_unref(item);
                g_main_loop_quit(state->loop);
                return;
        }
        /* The backend does not keep a ref: subscribers that do not keep it
         * must drop it */
        g_object_unref(item);
}

static void section_added_cb(__brisk_unused__ BriskBackend *backend, BriskSection *section,
                             __brisk_unused__ AppState *state)
{
        /* The backend hands out floating references; drop the ones we do not
         * keep */
        g_object_unref(section);
}

static gboolean create_apps_dir(gpointer v)
{
        AppState *state = v;
        autofree(GFile) *dir_file = NULL;
        GError *error = NULL;
        gchar *desktop_file = NULL;

        printf("[%.1fs] creating %s\n", now_s(), state->apps_dir);

        dir_file = g_file_new_for_path(state->apps_dir);
        if (!g_file_make_directory_with_parents(dir_file, NULL, &error)) {
                g_error("cannot create %s: %s", state->apps_dir, error->message);
        }
        g_clear_error(&error);

        desktop_file = g_build_filename(state->apps_dir, "brisk-test-spaced-app.desktop", NULL);
        if (!g_file_set_contents(desktop_file,
                                 "[Desktop Entry]\n"
                                 "Type=Application\n"
                                 "Name=Brisk Test Spaced App\n"
                                 "Exec=/bin/true\n"
                                 "Terminal=false\n",
                                 -1, &error)) {
                g_error("cannot write %s: %s", desktop_file, error->message);
        }
        g_clear_error(&error);
        g_free(desktop_file);

        return G_SOURCE_REMOVE;
}

static gboolean timeout_cb(gpointer v)
{
        AppState *state = v;

        printf("[%.1fs] timeout, found=%d\n", now_s(), state->found);
        g_main_loop_quit(state->loop);
        return G_SOURCE_REMOVE;
}

int main(void)
{
        autofree(gchar) *home = NULL;
        autofree(gchar) *data_dir = NULL;
        autofree(gchar) *sys_dir = NULL;
        autofree(GError) *error = NULL;
        BriskBackend *backend = NULL;
        AppState state = { FALSE, NULL, NULL };
        GMainLoop *loop = NULL;
        guint timeout_id = 0;

        home = g_strdup("/tmp/brisk-apps-dir-test-XXXXXX");
        if (mkdtemp(home) == NULL) {
                g_error("cannot create a test home");
        }

        g_setenv("HOME", home, TRUE);
        g_unsetenv("XDG_DATA_HOME");
        data_dir = g_build_filename(home, ".local/share", NULL);
        sys_dir = g_build_filename(home, "sys", NULL);
        /* The Flatpak export tree, none of which exists yet */
        state.apps_dir =
            g_build_filename(data_dir, "flatpak/exports/share/applications", NULL);
        /*
         * A real login puts the Flatpak export dir in XDG_DATA_DIRS (flatpak's
         * profile hook does it); keep that here so the menu tree scans it once
         * it is created, plus the real system dirs for mate-applications.menu.
         */
        {
                autofree(gchar) *xdg = g_strdup_printf("%s:%s/flatpak/exports/share:"
                                                       "/usr/local/share:/usr/share",
                                                       sys_dir, data_dir);
                g_setenv("XDG_DATA_DIRS", xdg, TRUE);
        }

        autofree(GFile) *mk_file = NULL;

        mk_file = g_file_new_for_path(data_dir);
        if (!g_file_make_directory_with_parents(mk_file, NULL, &error)) {
                g_error("cannot create %s: %s", data_dir, error->message);
        }
        g_clear_error(&error);
        g_object_unref(mk_file);
        mk_file = g_file_new_for_path(sys_dir);
        if (!g_file_make_directory_with_parents(mk_file, NULL, &error)) {
                g_error("cannot create %s: %s", sys_dir, error->message);
        }
        g_clear_error(&error);

        backend = brisk_apps_backend_new();
        state.loop = loop = g_main_loop_new(NULL, FALSE);
        g_signal_connect(backend, "item-added", G_CALLBACK(item_added_cb), &state);
        g_signal_connect(backend, "section-added", G_CALLBACK(section_added_cb), &state);
        brisk_backend_load(backend);

        /* The first build runs at idle; the directory appears well after it, so
         * only a watch on the not-yet-existing Flatpak tree can catch it */
        g_timeout_add(4000, create_apps_dir, &state);
        timeout_id = g_timeout_add_seconds(12, timeout_cb, &state);

        g_main_loop_run(loop);
        g_main_loop_unref(loop);

        g_free(state.apps_dir);

        if (!state.found) {
                fprintf(stderr,
                        "FAIL: the applications directory created after load never reached the "
                        "menu\n");
                return 1;
        }

        g_source_remove(timeout_id);
        g_object_unref(backend);
        return 0;
}