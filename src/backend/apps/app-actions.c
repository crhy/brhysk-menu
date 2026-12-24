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
#include "app-actions.h"
#include <gio/gio.h>
#include <gtk/gtk.h>
#include <glib/gi18n.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
BRISK_END_PEDANTIC

DEF_AUTOFREE(gchar, g_free)
DEF_AUTOFREE(GError, g_error_free)
DEF_AUTOFREE(GKeyFile, g_key_file_free)
DEF_AUTOFREE(GFile, g_object_unref)
DEF_AUTOFREE(GtkWidget, g_object_unref)
DEF_AUTOFREE(GdkPixbuf, g_object_unref)
DEF_AUTOFREE(GtkFileFilter, g_object_unref)
DEF_AUTOFREE(BriskAppOwner, brisk_app_owner_free)
DEF_AUTOFREE(BriskIconOverride, brisk_app_icon_override_free)

/**
 * The package systems we can drive, in owner-lookup order.
 */
static const struct {
        const gchar *tool;
} pkg_systems[BRISK_PKG_SYSTEM_COUNT] = {
        { "apt" },
        { "dnf" },
        { "zypper" },
        { "pacman" },
        { "eopkg" },
};

/**
 * Update programs to offer when an update exists, first found wins.
 */
static const gchar *const update_tools[] = {
        "spaced-update",
        "mintupdate",
        "gnome-software",
        "plasma-discover",
        "pamac-manager",
};

typedef struct {
        gboolean checked;
        gboolean present[BRISK_PKG_SYSTEM_COUNT];
} BriskPkgPresence;

static BriskPkgPresence pkg_presence = { FALSE, { FALSE } };

typedef struct {
        gchar *name;
        BriskAppOwner owner;
        gchar **stdout_buf;
        gchar **stderr_buf;
} BriskActionContext;

static inline gboolean brisk_has_executable(const gchar *name)
{
        autofree(gchar) *path = g_find_program_in_path(name);
        return path != NULL;
}

static void brisk_pkg_presence_check(void)
{
        if (pkg_presence.checked) {
                return;
        }
        pkg_presence.checked = TRUE;

        pkg_presence.present[BRISK_PKG_APT] =
            brisk_has_executable("dpkg-query") && brisk_has_executable("apt-get");
        if (brisk_has_executable("rpm")) {
                if (brisk_has_executable("dnf")) {
                        pkg_presence.present[BRISK_PKG_RPM_DNF] = TRUE;
                } else if (brisk_has_executable("zypper")) {
                        pkg_presence.present[BRISK_PKG_RPM_ZYPPER] = TRUE;
                }
        }
        pkg_presence.present[BRISK_PKG_PACMAN] = brisk_has_executable("pacman");
        pkg_presence.present[BRISK_PKG_EOPKG] = brisk_has_executable("eopkg");
}

void brisk_app_owner_free(BriskAppOwner *owner)
{
        if (!owner) {
                return;
        }
        g_free(owner->id);
        g_free(owner->scope);
        g_free(owner);
}

void brisk_app_icon_override_free(BriskIconOverride *override)
{
        if (!override) {
                return;
        }
        g_free(override->override_path);
        g_free(override->icon_path);
        g_free(override);
}

static void brisk_action_context_free(BriskActionContext *ctx)
{
        if (!ctx) {
                return;
        }
        g_free(ctx->name);
        brisk_app_owner_free(&ctx->owner);
        g_strfreev(ctx->stdout_buf);
        g_strfreev(ctx->stderr_buf);
        g_free(ctx);
}

/**
 * Desktop file ID for overrides: subdirectories survive as dashes, so
 * /usr/share/applications/kde/foo.desktop becomes kde-foo.
 */
gchar *brisk_app_actions_desktop_id(const gchar *desktop_file)
{
        const gchar *marker = NULL;
        const gchar *rel = NULL;
        autofree(gchar) *id = NULL;
        gchar *p = NULL;

        marker = g_strrstr(desktop_file, "/applications/");
        if (marker) {
                rel = marker + strlen("/applications/");
        } else {
                const gchar *slash = strrchr(desktop_file, '/');
                rel = slash ? slash + 1 : desktop_file;
        }

        id = g_strdup(rel);
        for (p = id; *p != '\0'; p++) {
                if (*p == '/') {
                        *p = '-';
                }
        }
        if (g_str_has_suffix(id, ".desktop")) {
                id[strlen(id) - strlen(".desktop")] = '\0';
        }
        return g_steal_pointer(&id);
}

/**
 * Run a command to completion, capturing its output and exit status. Quick
 * read-only probes only; anything that can take time runs asynchronously.
 */
static gboolean brisk_spawn_capture(const gchar *const *argv, gchar **out, gchar **err,
                                    gint *status)
{
        gchar **argv_copy = NULL;
        gchar *stdout_buf = NULL;
        gchar *stderr_buf = NULL;
        autofree(gchar) *resolved = NULL;
        autofree(GError) *error = NULL;
        guint n = 0;

        while (argv[n] != NULL) {
                n++;
        }
        argv_copy = g_new(gchar *, n + 1);
        for (guint i = 0; i < n; i++) {
                argv_copy[i] = g_strdup(argv[i]);
        }
        argv_copy[n] = NULL;

        if (!g_path_is_absolute(argv_copy[0])) {
                resolved = g_find_program_in_path(argv_copy[0]);
                if (!resolved) {
                        g_set_error_literal(&error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT,
                                            "No such file or directory");
                        g_warning("Unable to run %s: %s", argv[0], error->message);
                        g_strfreev(argv_copy);
                        return FALSE;
                }
                g_free(argv_copy[0]);
                argv_copy[0] = g_steal_pointer(&resolved);
        }

        if (!g_spawn_sync(NULL, argv_copy, NULL, G_SPAWN_DEFAULT, NULL, NULL, &stdout_buf,
                          &stderr_buf, status, &error)) {
                g_warning("Unable to run %s: %s", argv[0], error->message);
                g_strfreev(argv_copy);
                return FALSE;
        }
        g_strfreev(argv_copy);

        *out = stdout_buf;
        *err = stderr_buf;
        return TRUE;
}

static gboolean brisk_spawn_status(const gchar *const *argv, gint *status)
{
        gchar **argv_copy = NULL;
        autofree(gchar) *resolved = NULL;
        autofree(GError) *error = NULL;
        guint n = 0;

        while (argv[n] != NULL) {
                n++;
        }
        argv_copy = g_new(gchar *, n + 1);
        for (guint i = 0; i < n; i++) {
                argv_copy[i] = g_strdup(argv[i]);
        }
        argv_copy[n] = NULL;

        if (!g_path_is_absolute(argv_copy[0])) {
                resolved = g_find_program_in_path(argv_copy[0]);
                if (!resolved) {
                        g_set_error_literal(&error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT,
                                            "No such file or directory");
                        g_warning("Unable to run %s: %s", argv[0], error->message);
                        g_strfreev(argv_copy);
                        return FALSE;
                }
                g_free(argv_copy[0]);
                argv_copy[0] = g_steal_pointer(&resolved);
        }

        if (!g_spawn_sync(NULL, argv_copy, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL, status,
                          &error)) {
                g_warning("Unable to run %s: %s", argv[0], error->message);
                g_strfreev(argv_copy);
                return FALSE;
        }
        g_strfreev(argv_copy);
        return TRUE;
}

static gchar *brisk_owner_query(BriskPkgSystem system, const gchar *desktop_file)
{
        gchar *output = NULL;
        gchar *errout = NULL;
        autofree(gchar) *pkg = NULL;
        gint status = -1;

        if (system == BRISK_PKG_APT) {
                const gchar *const argv[] = {"dpkg-query", (gchar *)"-S", (gchar *)desktop_file,
                                  NULL };
                if (!brisk_spawn_capture(argv, &output, &errout, &status)) {
                        return NULL;
                }
        } else if (system == BRISK_PKG_RPM_DNF || system == BRISK_PKG_RPM_ZYPPER) {
                const gchar *const argv[] = {"rpm", (gchar *)"-qf", (gchar *)"--queryformat=%{name}",
                                  (gchar *)desktop_file, NULL };
                if (!brisk_spawn_capture(argv, &output, &errout, &status)) {
                        return NULL;
                }
        } else if (system == BRISK_PKG_PACMAN) {
                const gchar *const argv[] = {"pacman", (gchar *)"-Qo", (gchar *)desktop_file,
                                  NULL };
                if (!brisk_spawn_capture(argv, &output, &errout, &status)) {
                        return NULL;
                }
        } else {
                const gchar *const argv[] = {"eopkg", (gchar *)"list-who-owns",
                                  (gchar *)desktop_file, NULL };
                if (!brisk_spawn_capture(argv, &output, &errout, &status)) {
                        return NULL;
                }
        }

        if (status != 0) {
                g_free(output);
                g_free(errout);
                return NULL;
        }
        pkg = brisk_app_actions_parse_owner(system, output ? output : "");
        g_free(output);
        g_free(errout);
        return g_steal_pointer(&pkg);
}

BriskAppOwner *brisk_app_actions_find_owner(const gchar *desktop_file)
{
        BriskAppOwner *owner = g_new0(BriskAppOwner, 1);
        autofree(GKeyFile) *kf = NULL;
        autofree(gchar) *flatpak_id = NULL;
        gint status = -1;

        owner->kind = BRISK_APP_OWNER_NONE;

        kf = g_key_file_new();
        if (g_key_file_load_from_file(kf, desktop_file,
                                      G_KEY_FILE_KEEP_COMMENTS |
                                          G_KEY_FILE_KEEP_TRANSLATIONS,
                                      NULL)) {
                flatpak_id = g_key_file_get_string(kf, "Desktop Entry", "X-Flatpak", NULL);
        }

        if (flatpak_id) {
                const gchar *const user_argv[] = { "flatpak", "info", "--user", flatpak_id,
                                                  NULL };
                const gchar *const system_argv[] = { "flatpak", "info", "--system", flatpak_id,
                                                    NULL };

                if (brisk_spawn_status(user_argv, &status) && status == 0) {
                        owner->kind = BRISK_APP_OWNER_FLATPAK;
                        owner->id = g_strdup(flatpak_id);
                        owner->scope = g_strdup("user");
                        return owner;
                }
                if (brisk_spawn_status(system_argv, &status) && status == 0) {
                        owner->kind = BRISK_APP_OWNER_FLATPAK;
                        owner->id = g_strdup(flatpak_id);
                        owner->scope = g_strdup("system");
                        return owner;
                }
        }

        brisk_pkg_presence_check();
        for (guint i = 0; i < BRISK_PKG_SYSTEM_COUNT; i++) {
                if (!pkg_presence.present[i]) {
                        continue;
                }
                autofree(gchar) *pkg = brisk_owner_query((BriskPkgSystem)i, desktop_file);
                if (pkg) {
                        owner->kind = BRISK_APP_OWNER_PACKAGE;
                        owner->id = g_steal_pointer(&pkg);
                        owner->system = (BriskPkgSystem)i;
                        return owner;
                }
        }

        return owner;
}

/**
 * Package name out of an owner query's stdout.
 */
gchar *brisk_app_actions_parse_owner(BriskPkgSystem system, const gchar *output)
{
        gchar **lines = g_strsplit(output, "\n", -1);
        gchar **words = NULL;
        const gchar *line = NULL;
        const gchar *colon = NULL;
        gchar *ret = NULL;

        for (guint i = 0; lines[i] != NULL; i++) {
                if (*lines[i] != '\0') {
                        line = lines[i];
                        break;
                }
        }
        if (!line) {
                g_strfreev(lines);
                return NULL;
        }

        if (system == BRISK_PKG_APT) {
                /* "package: /path/in/package" */
                colon = strchr(line, ':');
                if (!colon || colon == line) {
                        g_strfreev(lines);
                        return NULL;
                }
                ret = g_strndup(line, (gsize)(colon - line));
                g_strfreev(lines);
                return ret;
        }

        /* rpm/pacman/eopkg print the name first; pacman prints "error: ..." */
        words = g_strsplit(line, " ", -1);
        if (!words[0] || *words[0] == '\0' || g_str_has_prefix(words[0], "error:")) {
                ret = NULL;
        } else {
                ret = g_strdup(words[0]);
        }
        g_strfreev(words);
        g_strfreev(lines);
        return ret;
}

/**
 * Heap-copy a NULL-terminated argv array so the caller owns it.
 */
static gchar **brisk_dup_argv(const gchar *const *argv)
{
        guint n = 0;
        gchar **copy = NULL;

        while (argv[n] != NULL) {
                n++;
        }
        copy = g_new(gchar *, n + 1);
        for (guint i = 0; i < n; i++) {
                copy[i] = g_strdup(argv[i]);
        }
        copy[n] = NULL;
        return copy;
}

/**
 * Resolve argv[0] to an absolute path. GLib's subprocess spawn does not
 * search PATH on its own.
 */
static gboolean brisk_resolve_argv0(gchar **argv)
{
        autofree(gchar) *resolved = NULL;

        if (!argv || !argv[0] || g_path_is_absolute(argv[0])) {
                return TRUE;
        }
        resolved = g_find_program_in_path(argv[0]);
        if (!resolved) {
                return FALSE;
        }
        g_free(argv[0]);
        argv[0] = g_steal_pointer(&resolved);
        return TRUE;
}

gchar **brisk_app_actions_removal_argv(BriskAppOwnerKind kind, const gchar *id,
                                       const gchar *scope, BriskPkgSystem system)
{
        if (kind == BRISK_APP_OWNER_FLATPAK) {
                if (g_strcmp0(scope, "user") == 0) {
                        const gchar *const argv[] = { "flatpak",   "uninstall", "--user",
                                                     "--noninteractive", "--delete-data", "--",
                                                     id, NULL };
                        return brisk_dup_argv(argv);
                }
                const gchar *const argv[] = { "pkexec",      "flatpak",
                                              "uninstall", "--system", "--noninteractive",
                                              "--delete-data", "--", id, NULL };
                return brisk_dup_argv(argv);
        }

        switch (system) {
        case BRISK_PKG_APT: {
                const gchar *const argv[] = { "pkexec",
                                              "env",
                                              "DEBIAN_FRONTEND=noninteractive",
                                              "LC_ALL=C",
                                              "apt-get",
                                              "remove",
                                              "-y",
                                              "--",
                                              id,
                                              NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_RPM_DNF: {
                const gchar *const argv[] = { "pkexec", "dnf", "-y", "remove", id, NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_RPM_ZYPPER: {
                const gchar *const argv[] = { "pkexec", "zypper", "-n", "remove", id, NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_PACMAN: {
                const gchar *const argv[] = { "pkexec", "pacman", "-R", "--noconfirm", id, NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_EOPKG: {
                const gchar *const argv[] = { "pkexec", "eopkg", "-y", "remove", id, NULL };
                return brisk_dup_argv(argv);
        }
        default:
                return NULL;
        }
}

gchar **brisk_app_actions_updates_argv(BriskAppOwnerKind kind, const gchar *id,
                                       const gchar *scope, BriskPkgSystem system)
{
        if (kind == BRISK_APP_OWNER_FLATPAK) {
                const gchar *const argv[] = { "flatpak",
                                              "remote-ls",
                                              scope,
                                              "--updates",
                                              "--columns=application",
                                              NULL };
                return brisk_dup_argv(argv);
        }

        switch (system) {
        case BRISK_PKG_APT: {
                const gchar *const argv[] = { "apt", "list", "--upgradable", NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_RPM_DNF: {
                /* dnf check-update exits 100 when an update is available */
                const gchar *const argv[] = { "dnf", "check-update", id, NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_RPM_ZYPPER: {
                const gchar *const argv[] = { "zypper", "-n", "list-updates", id, NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_PACMAN: {
                const gchar *const argv[] = { "pacman", "-Qu", NULL };
                return brisk_dup_argv(argv);
        }
        case BRISK_PKG_EOPKG: {
                const gchar *const argv[] = { "eopkg", "check-updates", NULL };
                return brisk_dup_argv(argv);
        }
        default:
                return NULL;
        }
}

/**
 * Whole-word match, so libfoo does not match libfoobar. Package names may
 * carry dots, underscores and plus signs, which stay inside a word.
 */
gboolean brisk_app_actions_output_has(const gchar *output, const gchar *needle)
{
        const gchar *p = output;
        gsize needle_len = strlen(needle);

        while (*p != '\0') {
                const gchar *start = p;
                while (*p != '\0' && (g_ascii_isalnum((guchar)*p) || *p == '.' || *p == '_' ||
                                      *p == '+' || *p == '-')) {
                        p++;
                }
                if (p > start) {
                        gsize len = (gsize)(p - start);
                        if (len == needle_len && strncmp(start, needle, len) == 0) {
                                return TRUE;
                        }
                }
                if (*p == '\0') {
                        break;
                }
                p++;
        }
        return FALSE;
}

/**
 * Packages apt would remove alongside the target, from "apt-get -s remove".
 */
gchar **brisk_app_actions_simulated_removals(const gchar *output, const gchar *pkg)
{
        gchar **lines = g_strsplit(output, "\n", -1);
        GPtrArray *extras = g_ptr_array_new();

        for (guint i = 0; lines[i] != NULL; i++) {
                const gchar *line = lines[i];
                if (!g_str_has_prefix(line, "Remv ")) {
                        continue;
                }
                gchar **words = g_strsplit(line + 5, " ", -1);
                if (words[0] && *words[0] != '\0' && g_strcmp0(words[0], pkg) != 0) {
                        g_ptr_array_add(extras, g_strdup(words[0]));
                }
                g_strfreev(words);
        }
        g_strfreev(lines);

        g_ptr_array_add(extras, NULL);
        return (gchar **)g_ptr_array_free(extras, FALSE);
}

static gchar *brisk_app_name(const gchar *desktop_file, const gchar *fallback)
{
        autofree(GKeyFile) *kf = NULL;
        autofree(gchar) *name = NULL;

        kf = g_key_file_new();
        if (!g_key_file_load_from_file(kf, desktop_file,
                                       G_KEY_FILE_KEEP_COMMENTS |
                                           G_KEY_FILE_KEEP_TRANSLATIONS,
                                       NULL)) {
                return g_strdup(fallback);
        }
        name = g_key_file_get_string(kf, "Desktop Entry", "Name", NULL);
        if (!name || *name == '\0') {
                g_free(name);
                return g_strdup(fallback);
        }
        return g_steal_pointer(&name);
}

static gchar *brisk_app_exec(const gchar *desktop_file)
{
        autofree(GKeyFile) *kf = NULL;
        autofree(gchar) *exec = NULL;

        kf = g_key_file_new();
        if (!g_key_file_load_from_file(kf, desktop_file,
                                       G_KEY_FILE_KEEP_COMMENTS |
                                           G_KEY_FILE_KEEP_TRANSLATIONS,
                                       NULL)) {
                return g_strdup(_("Not declared"));
        }
        exec = g_key_file_get_string(kf, "Desktop Entry", "Exec", NULL);
        if (!exec || *exec == '\0') {
                g_free(exec);
                return g_strdup(_("Not declared"));
        }
        return g_steal_pointer(&exec);
}

static gchar *brisk_app_type(const BriskAppOwner *owner)
{
        if (owner->kind == BRISK_APP_OWNER_FLATPAK) {
                return g_strdup_printf(_("Flatpak (%s, %s)"), owner->id, owner->scope);
        }
        if (owner->kind == BRISK_APP_OWNER_PACKAGE) {
                if (owner->system == BRISK_PKG_APT) {
                        return g_strdup_printf(_("Debian package (%s)"), owner->id);
                }
                return g_strdup_printf("%s package (%s)", pkg_systems[owner->system].tool,
                                       owner->id);
        }
        return g_strdup(_("Desktop launcher"));
}

static void brisk_info_dialog(const gchar *title, const gchar *text)
{
        autofree(GtkWidget) *dialog = NULL;

        dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                        GTK_MESSAGE_INFO, GTK_BUTTONS_OK, "%s", text);
        gtk_window_set_title(GTK_WINDOW(dialog), title);
        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
}

static void brisk_error_dialog(const gchar *title, const gchar *text)
{
        autofree(GtkWidget) *dialog = NULL;

        dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                        GTK_MESSAGE_ERROR, GTK_BUTTONS_OK, "%s", text);
        gtk_window_set_title(GTK_WINDOW(dialog), title);
        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
}

/**
 * The real reason a removal failed: Spaced Update's line first, then apt's
 * "E: " line, then the last output line.
 */
static gchar *brisk_failure_reason(gchar **stdout_buf, gchar **stderr_buf)
{
        gchar *const *streams[] = { stdout_buf, stderr_buf };

        for (guint s = 0; s < G_N_ELEMENTS(streams); s++) {
                gchar **buf = streams[s];
                if (!buf) {
                        continue;
                }
                autofree(gchar) *last = NULL;

                for (guint i = 0; buf[i] != NULL; i++) {
                        if (g_str_has_prefix(buf[i], "Spaced Update: ")) {
                                return g_strdup(buf[i]);
                        }
                        if (g_str_has_prefix(buf[i], "E: ")) {
                                return g_strdup(buf[i]);
                        }
                        if (*buf[i] != '\0') {
                                g_free(last);
                                last = g_strdup(buf[i]);
                        }
                }
                if (last) {
                        return g_steal_pointer(&last);
                }
        }
        return g_strdup(_("the package manager refused"));
}

static void brisk_removal_wait_done(GObject *obj, GAsyncResult *res, gpointer user_data);

static void brisk_removal_communicate_done(GObject *obj, GAsyncResult *res, gpointer user_data)
{
        GSubprocess *sub = G_SUBPROCESS(obj);
        BriskActionContext *ctx = user_data;
        autofree(GError) *error = NULL;

        g_subprocess_communicate_utf8_finish(sub, res, ctx->stdout_buf, ctx->stderr_buf, &error);
        g_subprocess_wait_async(sub, NULL, brisk_removal_wait_done, ctx);
}

static void brisk_removal_wait_done(GObject *obj, GAsyncResult *res, gpointer user_data)
{
        GSubprocess *sub = G_SUBPROCESS(obj);
        BriskActionContext *ctx = user_data;
        autofree(GError) *error = NULL;
        autofree(gchar) *name_copy = NULL;
        gint status = -1;

        g_subprocess_wait_finish(sub, res, &error);
        status = g_subprocess_get_exit_status(sub);
        name_copy = g_strdup(ctx->name);

        if (status == 126) {
                /* The password window was closed; stay silent */
                goto done;
        }
        if (status == 0) {
                autofree(gchar) *text = g_strdup_printf(_("%s was removed."), name_copy);
                brisk_info_dialog(_("Uninstalled"), text);
                goto done;
        }
        {
                autofree(gchar) *reason = brisk_failure_reason(ctx->stdout_buf, ctx->stderr_buf);
                autofree(gchar) *text =
                    g_strdup_printf(_("%s could not be removed. %s"), name_copy, reason);
                brisk_error_dialog(_("Application action"), text);
        }

done:
        g_free(name_copy);
        brisk_action_context_free(ctx);
}

static void brisk_run_removal(BriskActionContext *ctx)
{
        autofree(GError) *error = NULL;
        autofree(gchar) **argv = NULL;
        GSubprocess *sub = NULL;

        argv = brisk_app_actions_removal_argv(ctx->owner.kind, ctx->owner.id, ctx->owner.scope,
                                              ctx->owner.system);
        if (!brisk_resolve_argv0(argv)) {
                autofree(gchar) *text = g_strdup_printf(
                    _("%s could not be removed. %s is not installed."), ctx->name, argv[0]);
                brisk_error_dialog(_("Application action"), text);
                brisk_action_context_free(ctx);
                return;
        }
        sub = g_subprocess_newv((const gchar *const *)argv,
                                G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                    G_SUBPROCESS_FLAGS_STDERR_PIPE,
                                &error);
        if (!sub) {
                autofree(gchar) *text =
                    g_strdup_printf(_("%s could not be removed. %s"), ctx->name, error->message);
                brisk_error_dialog(_("Application action"), text);
                brisk_action_context_free(ctx);
                return;
        }
        g_subprocess_communicate_utf8_async(sub, NULL, NULL, brisk_removal_communicate_done,
                                            ctx);
}

static void brisk_app_action_uninstall(const gchar *desktop_file)
{
        autofree(BriskAppOwner) *owner = NULL;
        autofree(gchar) *name = NULL;
        autofree(gchar) *text = NULL;
        autofree(GtkWidget) *dialog = NULL;
        BriskActionContext *ctx = NULL;
        gboolean confirmed = FALSE;

        owner = brisk_app_actions_find_owner(desktop_file);
        name = brisk_app_name(desktop_file, brisk_app_actions_desktop_id(desktop_file));

        if (owner->kind == BRISK_APP_OWNER_NONE) {
                text = g_strdup_printf(_("%s is not owned by an installed Flatpak or package."),
                                       name);
                brisk_error_dialog(_("Application action"), text);
                return;
        }

        if (owner->kind == BRISK_APP_OWNER_FLATPAK) {
                text = g_strdup_printf(_("Remove %s and its application data?"), name);
        } else if (owner->system == BRISK_PKG_APT) {
                gchar *output = NULL;
                gchar **extras = NULL;
                autofree(gchar) *joined = NULL;

                /* Simulate first and name everything else that goes */
                const gchar *const argv[] = { "apt-get", "-s", "remove", "-y", "--", owner->id,
                                              NULL };
                if (brisk_spawn_capture(argv, &output, NULL, NULL)) {
                        extras = brisk_app_actions_simulated_removals(output ? output : "",
                                                                     owner->id);
                        if (extras[0]) {
                                joined = g_strjoinv(", ", extras);
                        }
                        g_strfreev(extras);
                }
                g_free(output);
                if (joined) {
                        text = g_strdup_printf(
                            _("Remove Debian package %s? Other software may depend on it.\n"
                              "This will also remove: %s"),
                            owner->id, joined);
                } else {
                        text = g_strdup_printf(_("Remove Debian package %s? Other software may "
                                               "depend on it."),
                                               owner->id);
                }
        } else {
                text = g_strdup_printf(_("Remove %s package %s? Other software may depend on it."),
                                       pkg_systems[owner->system].tool, owner->id);
        }

        dialog = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                        GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", text);
        gtk_window_set_title(GTK_WINDOW(dialog), _("Uninstall?"));
        gtk_dialog_add_button(GTK_DIALOG(dialog), _("Cancel"), GTK_RESPONSE_CANCEL);
        gtk_dialog_add_button(GTK_DIALOG(dialog), _("Uninstall"), GTK_RESPONSE_OK);
        confirmed = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK;
        gtk_widget_destroy(dialog);

        if (!confirmed) {
                return;
        }

        ctx = g_new0(BriskActionContext, 1);
        ctx->name = g_strdup(name);
        ctx->owner = *owner;
        owner->id = NULL;
        owner->scope = NULL;
        brisk_run_removal(ctx);
}

static void brisk_app_action_properties(const gchar *desktop_file)
{
        autofree(BriskAppOwner) *owner = NULL;
        autofree(gchar) *name = NULL;
        autofree(gchar) *exec = NULL;
        autofree(gchar) *type = NULL;
        autofree(gchar) *text = NULL;
        autofree(gchar) *title = NULL;

        owner = brisk_app_actions_find_owner(desktop_file);
        name = brisk_app_name(desktop_file, brisk_app_actions_desktop_id(desktop_file));
        exec = brisk_app_exec(desktop_file);
        type = brisk_app_type(owner);
        text = g_strdup_printf(_("Name: %s\nType: %s\nCommand: %s\nLauncher: %s"), name, type,
                               exec, desktop_file);
        title = g_strdup_printf("%s — Properties", name);
        brisk_info_dialog(title, text);
}

static void brisk_app_icon_update_preview(GtkFileChooser *chooser, __brisk_unused__ gpointer v)
{
        autofree(gchar) *file = NULL;
        autofree(GdkPixbuf) *pixbuf = NULL;

        file = gtk_file_chooser_get_preview_filename(chooser);
        if (!file) {
                gtk_file_chooser_set_preview_widget_active(chooser, FALSE);
                return;
        }
        pixbuf = gdk_pixbuf_new_from_file_at_scale(file, 128, 128, TRUE, NULL);
        if (!pixbuf) {
                gtk_file_chooser_set_preview_widget_active(chooser, FALSE);
                return;
        }
        gtk_image_set_from_pixbuf(GTK_IMAGE(gtk_file_chooser_get_preview_widget(chooser)),
                                  pixbuf);
        gtk_file_chooser_set_preview_widget_active(chooser, TRUE);
}

static void brisk_app_action_change_icon(const gchar *desktop_file)
{
        autofree(gchar) *name = NULL;
        autofree(gchar) *title = NULL;
        autofree(GtkWidget) *dialog = NULL;
        autofree(GtkWidget) *preview = NULL;
        autofree(GtkFileFilter) *filter = NULL;
        autofree(gchar) *file = NULL;
        autofree(gchar) *extension = NULL;
        autofree(BriskIconOverride) *override = NULL;

        name = brisk_app_name(desktop_file, brisk_app_actions_desktop_id(desktop_file));
        title = g_strdup_printf(_("Choose an icon for %s"), name);

        dialog = gtk_file_chooser_dialog_new(title, NULL, GTK_FILE_CHOOSER_ACTION_OPEN,
                                             "_Cancel", GTK_RESPONSE_CANCEL, "_Open",
                                             GTK_RESPONSE_OK, NULL);

        filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, _("Images"));
        gtk_file_filter_add_pattern(filter, "*.png");
        gtk_file_filter_add_pattern(filter, "*.svg");
        gtk_file_filter_add_pattern(filter, "*.xpm");
        gtk_file_filter_add_pattern(filter, "*.jpg");
        gtk_file_filter_add_pattern(filter, "*.jpeg");
        gtk_file_filter_add_pattern(filter, "*.webp");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);

        preview = gtk_image_new();
        gtk_file_chooser_set_preview_widget(GTK_FILE_CHOOSER(dialog), preview);
        g_signal_connect(dialog, "update-preview", G_CALLBACK(brisk_app_icon_update_preview),
                         NULL);

        if (gtk_dialog_run(GTK_DIALOG(dialog)) != GTK_RESPONSE_OK) {
                gtk_widget_destroy(dialog);
                return;
        }

        file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        gtk_widget_destroy(dialog);

        if (!file || !g_file_test(file, G_FILE_TEST_IS_REGULAR)) {
                brisk_error_dialog(_("Application action"), _("The selected icon is not a file."));
                return;
        }

        {
                const gchar *dot = strrchr(file, '.');
                extension = g_utf8_strdown(dot ? dot + 1 : "", -1);
        }
        {
                static const gchar *const known[] = { "png", "svg", "xpm", "jpg", "jpeg", "webp" };
                gboolean ok = FALSE;
                for (guint i = 0; i < G_N_ELEMENTS(known); i++) {
                        if (g_strcmp0(extension, known[i]) == 0) {
                                ok = TRUE;
                                break;
                        }
                }
                if (!ok) {
                        brisk_error_dialog(_("Application action"),
                                           _("Choose a PNG, SVG, XPM, JPEG, or WebP image."));
                        return;
                }
        }

        override = brisk_app_actions_write_icon_override(desktop_file, file);
        if (!override) {
                brisk_error_dialog(_("Application action"), _("The icon could not be saved."));
                return;
        }

        if (brisk_has_executable("update-desktop-database")) {
                autofree(gchar) *app_dir =
                    g_build_filename(g_get_user_data_dir(), "applications", NULL);
                autofree(gchar) **argv = g_new(gchar *, 3);
                argv[0] = g_strdup("update-desktop-database");
                argv[1] = g_strdup(app_dir);
                argv[2] = NULL;
                autofree(GError) *error = NULL;
                GSubprocess *sub = NULL;
                if (brisk_resolve_argv0(argv)) {
                        sub = g_subprocess_newv((const gchar *const *)argv,
                                                G_SUBPROCESS_FLAGS_NONE, &error);
                }
                if (sub) {
                        g_subprocess_communicate_utf8_async(sub, NULL, NULL, NULL, NULL);
                }
        }

        {
                autofree(gchar) *text =
                    g_strdup_printf(_("%s now uses the selected icon. The menu may take a moment "
                                      "to refresh."),
                                    name);
                brisk_info_dialog(_("Icon changed"), text);
        }
}

/**
 * Write a GKeyFile out atomically: temp file in the same directory, mode
 * 0644, then rename over the target.
 */
static gboolean brisk_write_keyfile(GKeyFile *kf, const gchar *path)
{
        autofree(gchar) *dir = NULL;
        autofree(gchar) *tmpl = NULL;
        autofree(gchar) *data = NULL;
        gsize len = 0;
        autofree(GError) *error = NULL;
        gint fd = -1;

        dir = g_path_get_dirname(path);
        tmpl = g_strdup_printf("%s/.brhysk-XXXXXX", dir);
        fd = g_mkstemp(tmpl);
        if (fd < 0) {
                return FALSE;
        }
        data = g_key_file_to_data(kf, &len, &error);
        if (!data) {
                close(fd);
                unlink(tmpl);
                return FALSE;
        }
        if (write(fd, data, len) < 0) {
                close(fd);
                unlink(tmpl);
                return FALSE;
        }
        close(fd);
        chmod(tmpl, 0644);
        if (rename(tmpl, path) != 0) {
                unlink(tmpl);
                return FALSE;
        }
        return TRUE;
}

BriskIconOverride *brisk_app_actions_write_icon_override(const gchar *desktop_file,
                                                         const gchar *image)
{
        autofree(gchar) *id = NULL;
        autofree(gchar) *extension = NULL;
        autofree(gchar) *icon_dir = NULL;
        autofree(gchar) *icon_path = NULL;
        autofree(gchar) *app_dir = NULL;
        autofree(gchar) *override_path = NULL;
        autofree(GKeyFile) *kf = NULL;
        autofree(GFile) *src = NULL;
        autofree(GFile) *dst = NULL;
        autofree(GError) *error = NULL;
        BriskIconOverride *ret = NULL;

        id = brisk_app_actions_desktop_id(desktop_file);
        {
                const gchar *dot = strrchr(image, '.');
                extension = g_utf8_strdown(dot ? dot + 1 : "", -1);
        }
        icon_dir = g_build_filename(g_get_user_data_dir(), "icons", "brhysk-custom", NULL);
        icon_path = g_strdup_printf("%s/%s.%s", icon_dir, id, extension);
        app_dir = g_build_filename(g_get_user_data_dir(), "applications", NULL);
        override_path = g_strdup_printf("%s/%s.desktop", app_dir, id);

        g_mkdir_with_parents(icon_dir, 0755);
        g_mkdir_with_parents(app_dir, 0755);

        src = g_file_new_for_path(image);
        dst = g_file_new_for_path(icon_path);
        if (!g_file_copy(src, dst, G_FILE_COPY_OVERWRITE, NULL, NULL, NULL, &error)) {
                g_warning("icon copy failed: %s", error->message);
                return NULL;
        }

        kf = g_key_file_new();
        if (!g_key_file_load_from_file(kf, desktop_file,
                                       G_KEY_FILE_KEEP_COMMENTS |
                                           G_KEY_FILE_KEEP_TRANSLATIONS,
                                       &error)) {
                g_warning("keyfile load failed: %s", error->message);
                return NULL;
        }
        g_key_file_set_string(kf, "Desktop Entry", "Icon", icon_path);
        if (!brisk_write_keyfile(kf, override_path)) {
                g_warning("keyfile write failed for %s", override_path);
                return NULL;
        }

        ret = g_new0(BriskIconOverride, 1);
        ret->override_path = g_steal_pointer(&override_path);
        ret->icon_path = g_steal_pointer(&icon_path);
        return ret;
}

/**
 * Does an override of ours exist? The old script used icons/spaced-custom;
 * both count as ours.
 */
gboolean brisk_app_actions_has_custom_icon(const gchar *desktop_file)
{
        autofree(gchar) *id = NULL;
        autofree(gchar) *override_path = NULL;
        autofree(GKeyFile) *kf = NULL;
        autofree(gchar) *icon = NULL;
        autofree(gchar) *new_dir = NULL;
        autofree(gchar) *old_dir = NULL;
        gboolean ret = FALSE;

        id = brisk_app_actions_desktop_id(desktop_file);
        override_path = g_strdup_printf("%s/applications/%s.desktop",
                                        g_get_user_data_dir(), id);
        if (!g_file_test(override_path, G_FILE_TEST_IS_REGULAR)) {
                return FALSE;
        }

        kf = g_key_file_new();
        if (!g_key_file_load_from_file(kf, override_path,
                                       G_KEY_FILE_KEEP_COMMENTS |
                                           G_KEY_FILE_KEEP_TRANSLATIONS,
                                       NULL)) {
                return FALSE;
        }
        icon = g_key_file_get_string(kf, "Desktop Entry", "Icon", NULL);
        if (!icon) {
                return FALSE;
        }

        new_dir = g_build_filename(g_get_user_data_dir(), "icons", "brhysk-custom", NULL);
        old_dir = g_build_filename(g_get_user_data_dir(), "icons", "spaced-custom", NULL);
        ret = g_str_has_prefix(icon, new_dir) || g_str_has_prefix(icon, old_dir);
        return ret;
}

static void brisk_app_action_restore_icon(const gchar *desktop_file)
{
        autofree(gchar) *id = NULL;
        autofree(gchar) *override_path = NULL;
        autofree(GKeyFile) *kf = NULL;
        autofree(gchar) *icon = NULL;
        autofree(gchar) *new_dir = NULL;
        autofree(gchar) *old_dir = NULL;
        autofree(gchar) *name = NULL;

        id = brisk_app_actions_desktop_id(desktop_file);
        override_path = g_strdup_printf("%s/applications/%s.desktop",
                                        g_get_user_data_dir(), id);
        if (!g_file_test(override_path, G_FILE_TEST_IS_REGULAR)) {
                return;
        }

        kf = g_key_file_new();
        if (!g_key_file_load_from_file(kf, override_path,
                                       G_KEY_FILE_KEEP_COMMENTS |
                                           G_KEY_FILE_KEEP_TRANSLATIONS,
                                       NULL)) {
                return;
        }
        icon = g_key_file_get_string(kf, "Desktop Entry", "Icon", NULL);
        if (!icon) {
                return;
        }

        new_dir = g_build_filename(g_get_user_data_dir(), "icons", "brhysk-custom", NULL);
        old_dir = g_build_filename(g_get_user_data_dir(), "icons", "spaced-custom", NULL);
        if (!g_str_has_prefix(icon, new_dir) && !g_str_has_prefix(icon, old_dir)) {
                /* An Icon of someone else's; leave it alone */
                return;
        }

        /* Remove only our Icon change; everything else in the override stays */
        g_key_file_remove_key(kf, "Desktop Entry", "Icon", NULL);
        if (!brisk_write_keyfile(kf, override_path)) {
                brisk_error_dialog(_("Application action"),
                                   _("The default icon could not be restored."));
                return;
        }
        unlink(icon);

        name = brisk_app_name(desktop_file, id);
        {
                autofree(gchar) *text =
                    g_strdup_printf(_("%s is back to its default icon."), name);
                brisk_info_dialog(_("Icon restored"), text);
        }
}

static void brisk_updates_wait_done(GObject *obj, GAsyncResult *res, gpointer user_data);

static void brisk_updates_communicate_done(GObject *obj, GAsyncResult *res, gpointer user_data)
{
        GSubprocess *sub = G_SUBPROCESS(obj);
        BriskActionContext *ctx = user_data;
        autofree(GError) *error = NULL;

        g_subprocess_communicate_utf8_finish(sub, res, ctx->stdout_buf, ctx->stderr_buf, &error);
        g_subprocess_wait_async(sub, NULL, brisk_updates_wait_done, ctx);
}

static void brisk_updates_wait_done(GObject *obj, GAsyncResult *res, gpointer user_data)
{
        GSubprocess *sub = G_SUBPROCESS(obj);
        BriskActionContext *ctx = user_data;
        autofree(GError) *error = NULL;
        autofree(gchar) *name_copy = NULL;
        gboolean available = FALSE;
        gint status = -1;

        g_subprocess_wait_finish(sub, res, &error);
        status = g_subprocess_get_exit_status(sub);
        name_copy = g_strdup(ctx->name);

        if (ctx->owner.kind == BRISK_APP_OWNER_FLATPAK) {
                for (guint i = 0; ctx->stdout_buf && ctx->stdout_buf[i] != NULL; i++) {
                        if (g_strcmp0(ctx->stdout_buf[i], ctx->owner.id) == 0) {
                                available = TRUE;
                                break;
                        }
                }
        } else if (ctx->owner.system == BRISK_PKG_RPM_DNF) {
                /* dnf check-update exits 100 when an update exists */
                available = (status == 100);
        } else {
                for (guint i = 0; ctx->stdout_buf && ctx->stdout_buf[i] != NULL; i++) {
                        if (brisk_app_actions_output_has(ctx->stdout_buf[i], ctx->owner.id)) {
                                available = TRUE;
                                break;
                        }
                }
        }

        if (!available) {
                autofree(gchar) *text =
                    g_strdup_printf(_("%s is up to date in the currently refreshed package "
                                      "data."),
                                    name_copy);
                brisk_info_dialog(_("No update found"), text);
                goto done;
        }

        {
                const gchar *tool = NULL;
                for (guint i = 0; i < G_N_ELEMENTS(update_tools); i++) {
                        if (brisk_has_executable(update_tools[i])) {
                                tool = update_tools[i];
                                break;
                        }
                }
                if (tool) {
                        autofree(GtkWidget) *dialog = NULL;
                        autofree(gchar) *ok_label = g_strdup_printf(_("Open %s"), tool);
                        autofree(gchar) *text =
                            g_strdup_printf(_("An update is available for %s."), name_copy);

                        dialog = gtk_message_dialog_new(NULL,
                                                        GTK_DIALOG_MODAL |
                                                            GTK_DIALOG_DESTROY_WITH_PARENT,
                                                        GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                                                        "%s", text);
                        gtk_window_set_title(GTK_WINDOW(dialog), _("Update available"));
                        gtk_dialog_add_button(GTK_DIALOG(dialog), _("Not now"),
                                              GTK_RESPONSE_CANCEL);
                        gtk_dialog_add_button(GTK_DIALOG(dialog), ok_label, GTK_RESPONSE_OK);
                        if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_OK) {
                                const gchar *const argv[] = { tool, NULL };
                                autofree(GError) *spawn_error = NULL;
                                if (!g_spawn_async(NULL, (gchar **)argv, NULL, G_SPAWN_DEFAULT,
                                                  NULL, NULL, NULL, &spawn_error)) {
                                        g_warning("Unable to start %s: %s", tool,
                                                  spawn_error->message);
                                }
                        }
                        gtk_widget_destroy(dialog);
                } else {
                        /* No update program found; just say so */
                        autofree(gchar) *text =
                            g_strdup_printf(_("An update is available for %s."), name_copy);
                        brisk_info_dialog(_("Update available"), text);
                }
        }

done:
        g_free(name_copy);
        brisk_action_context_free(ctx);
}

static void brisk_app_action_check_updates(const gchar *desktop_file)
{
        autofree(BriskAppOwner) *owner = NULL;
        autofree(gchar) *name = NULL;
        BriskActionContext *ctx = NULL;
        autofree(GError) *error = NULL;
        GSubprocess *sub = NULL;

        owner = brisk_app_actions_find_owner(desktop_file);
        name = brisk_app_name(desktop_file, brisk_app_actions_desktop_id(desktop_file));

        if (owner->kind == BRISK_APP_OWNER_NONE) {
                autofree(gchar) *text = g_strdup_printf(
                    _("Updates cannot be checked because %s has no installed package owner."),
                    name);
                brisk_error_dialog(_("Application action"), text);
                return;
        }

        ctx = g_new0(BriskActionContext, 1);
        ctx->name = g_strdup(name);
        ctx->owner = *owner;
        owner->id = NULL;
        owner->scope = NULL;

        autofree(gchar) **upd_argv = brisk_app_actions_updates_argv(
            ctx->owner.kind, ctx->owner.id, ctx->owner.scope, ctx->owner.system);
        if (!brisk_resolve_argv0(upd_argv)) {
                autofree(gchar) *text = g_strdup_printf(
                    _("Updates could not be checked. %s is not installed."), upd_argv[0]);
                brisk_error_dialog(_("Application action"), text);
                brisk_action_context_free(ctx);
                return;
        }
        sub = g_subprocess_newv((const gchar *const *)upd_argv,
                                G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                    G_SUBPROCESS_FLAGS_STDERR_PIPE,
                                &error);
        if (!sub) {
                autofree(gchar) *text =
                    g_strdup_printf(_("Updates could not be checked. %s"), error->message);
                brisk_error_dialog(_("Application action"), text);
                brisk_action_context_free(ctx);
                return;
        }
        g_subprocess_communicate_utf8_async(sub, NULL, NULL, brisk_updates_communicate_done,
                                            ctx);
}

void brisk_app_actions_run(BriskAppAction action, const gchar *desktop_file)
{
        switch (action) {
        case BRISK_APP_ACTION_PROPERTIES:
                brisk_app_action_properties(desktop_file);
                break;
        case BRISK_APP_ACTION_CHANGE_ICON:
                brisk_app_action_change_icon(desktop_file);
                break;
        case BRISK_APP_ACTION_UNINSTALL:
                brisk_app_action_uninstall(desktop_file);
                break;
        case BRISK_APP_ACTION_CHECK_UPDATES:
                brisk_app_action_check_updates(desktop_file);
                break;
        case BRISK_APP_ACTION_RESTORE_ICON:
                brisk_app_action_restore_icon(desktop_file);
                break;
        default:
                break;
        }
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