/*
 * This file is part of brisk-menu.
 *
 * Copyright © 2017-2020 Brisk Menu Developers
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
#include "apps-backend.h"
#include "apps-item.h"
#include "apps-section.h"
#include <gio/gio.h>
#include <glib/gi18n.h>

#define MATEMENU_I_KNOW_THIS_IS_UNSTABLE
#include <matemenu-tree.h>
BRISK_END_PEDANTIC

/**
 * Main application menu ID
 */
#define APPS_MENU_ID "mate-applications.menu"

/**
 * Settings menu ID
 */
#define SETTINGS_MENU_ID "mate-settings.menu"

/**
 * We'll perform reloads 2 seconds after we get the last change
 * notification
 */
#define BRISK_RELOAD_TIME 2000

/**
 * When no file monitor is available for a directory we rescan it this often
 * instead, so a directory or desktop file appearing later is still noticed
 */
#define BRISK_POLL_TIME 500

struct _BriskAppsBackendClass {
        BriskBackendClass parent_class;
};

/**
 * BriskAppsBackend implements support for .desktop files in Brisk
 */
struct _BriskAppsBackend {
        BriskBackend parent;
        GAppInfoMonitor *monitor;
        guint monitor_handler_id;
        guint monitor_source_id;
        guint idle_source_id;
        gboolean loaded;
        gboolean startup;
        GSList *pending_sections;
        GSList *dir_monitors;
        GSList *poll_dirs;
        guint poll_source_id;
};

G_DEFINE_TYPE(BriskAppsBackend, brisk_apps_backend, BRISK_TYPE_BACKEND)

/**
 * A directory we could not put a file monitor on; we watch its entry count and
 * treat a change as a reload trigger
 */
typedef struct {
        gchar *path;
        gint last_count;
} BriskPollDir;

static void brisk_poll_dir_free(gpointer data)
{
        BriskPollDir *dir = data;

        g_free(dir->path);
        g_free(dir);
}

typedef gchar *gstrv;
DEF_AUTOFREE(gstrv, g_strfreev)
DEF_AUTOFREE(GSimpleAction, g_object_unref)

static gboolean brisk_apps_backend_load(BriskBackend *backend);
static gboolean brisk_apps_backend_build_from_tree(BriskAppsBackend *self, const gchar *id,
                                                GHashTable *seen);
static void brisk_apps_backend_recurse_root(BriskAppsBackend *self,
                                            MateMenuTreeDirectory *directory,
                                            MateMenuTreeDirectory *root, GHashTable *seen);
static void brisk_apps_backend_changed(BriskAppsBackend *backend, gpointer v);
static gboolean brisk_apps_backend_reload(BriskAppsBackend *backend);
static void brisk_apps_backend_dir_changed(GFileMonitor *fm, GFile *file, GFile *other,
                                           GFileMonitorEvent event, BriskAppsBackend *self);
static gint brisk_apps_backend_count_dir(BriskPollDir *dir);
static gboolean brisk_apps_backend_poll(BriskAppsBackend *self);
static void brisk_apps_backend_watch_app_dirs(BriskAppsBackend *self);
static void brisk_apps_backend_unwatch_app_dirs(BriskAppsBackend *self);
static void brisk_apps_backend_launch_action(GSimpleAction *action, GVariant *parameter,
                                             BriskBackend *backend);
static void brisk_apps_backend_launch_app_action(GSimpleAction *action, GVariant *parameter,
                                                 BriskBackend *backend);

DEF_AUTOFREE(gchar, g_free)
DEF_AUTOFREE(GSList, g_slist_free)
DEF_AUTOFREE(GFile, g_object_unref)
DEF_AUTOFREE(GFileMonitor, g_object_unref)
DEF_AUTOFREE(GFileEnumerator, g_object_unref)
DEF_AUTOFREE(BriskAppOwner, brisk_app_owner_free)
DEF_AUTOFREE(MateMenuTreeDirectory, matemenu_tree_item_unref)
DEF_AUTOFREE(MateMenuTreeEntry, matemenu_tree_item_unref)
DEF_AUTOFREE(MateMenuTreeIter, matemenu_tree_iter_unref)
DEF_AUTOFREE(MateMenuTree, g_object_unref)
DEF_AUTOFREE(GDesktopAppInfo, g_object_unref)
DEF_AUTOFREE(GError, g_error_free)

/**
 * Due to a glib weirdness we must fully invalidate the monitor's cache
 * to force reload events to work again.
 */
static inline void brisk_apps_backend_reset_monitor(void)
{
        g_list_free_full(g_app_info_get_all(), g_object_unref);
}

/**
 * GAppInfoMonitor only watches the application directories that exist when it
 * starts. A directory that appears later - a Flatpak export directory created
 * on first install, for instance - would never notify us. Watch the deepest
 * existing ancestor of every candidate directory instead, so its creation is
 * an event too.
 */
static void brisk_apps_backend_unwatch_app_dirs(BriskAppsBackend *self)
{
        g_slist_free_full(self->dir_monitors, g_object_unref);
        self->dir_monitors = NULL;

        if (self->poll_source_id > 0) {
                g_source_remove(self->poll_source_id);
                self->poll_source_id = 0;
        }
        g_slist_free_full(self->poll_dirs, brisk_poll_dir_free);
        self->poll_dirs = NULL;
}

static void brisk_apps_backend_watch_one_dir(BriskAppsBackend *self, const gchar *path)
{
        autofree(GFile) *file = NULL;
        autofree(GFileMonitor) *fm = NULL;

        file = g_file_new_for_path(path);

        while (!g_file_query_exists(file, NULL)) {
                autofree(GFile) *parent = NULL;

                parent = g_file_get_parent(file);
                if (parent == NULL) {
                        return;
                }

                g_object_unref(file);
                file = g_steal_pointer(&parent);
        }

        autofree(GError) *error = NULL;

        fm = g_file_monitor_directory(file, G_FILE_MONITOR_NONE, NULL, &error);
        if (fm == NULL) {
                /* No file monitor is available for this directory (for instance the
                 * machine has no inotify instances left). Poll it instead so a
                 * directory or desktop file that appears later is still noticed. */
                BriskPollDir *dir = g_new0(BriskPollDir, 1);

                dir->path = g_strdup(path);
                dir->last_count = -1;
                self->poll_dirs = g_slist_append(self->poll_dirs, dir);

                if (self->poll_source_id == 0) {
                        self->poll_source_id = g_timeout_add_full(G_PRIORITY_LOW,
                                                                 BRISK_POLL_TIME,
                                                                 (GSourceFunc)brisk_apps_backend_poll,
                                                                 self,
                                                                 NULL);
                }
                return;
        }

        g_signal_connect(fm, "changed", G_CALLBACK(brisk_apps_backend_dir_changed), self);
        self->dir_monitors = g_slist_prepend(self->dir_monitors, g_steal_pointer(&fm));
}

static gint brisk_apps_backend_count_dir(BriskPollDir *dir)
{
        autofree(GFile) *file = NULL;
        gint count = 0;

        file = g_file_new_for_path(dir->path);
        if (g_file_query_exists(file, NULL)) {
                autofree(GFileEnumerator) *enumerator = NULL;

                enumerator = g_file_enumerate_children(file, "standard::name",
                                                       G_FILE_QUERY_INFO_NONE, NULL, NULL);
                if (enumerator != NULL) {
                        GFileInfo *info = NULL;

                        while ((info = g_file_enumerator_next_file(enumerator, NULL, NULL)) != NULL) {
                                count++;
                                g_object_unref(info);
                        }
                }
        }

        return count;
}

static gboolean brisk_apps_backend_poll(BriskAppsBackend *self)
{
        gboolean changed = FALSE;

        for (GSList *elem = self->poll_dirs; elem; elem = elem->next) {
                BriskPollDir *dir = elem->data;
                gint count = brisk_apps_backend_count_dir(dir);

                if (dir->last_count < 0) {
                        dir->last_count = count;
                } else if (dir->last_count != count) {
                        dir->last_count = count;
                        changed = TRUE;
                }
        }

        if (changed) {
                brisk_apps_backend_changed(self, NULL);
        }

        return G_SOURCE_CONTINUE;
}

static void brisk_apps_backend_watch_app_dirs(BriskAppsBackend *self)
{
        autofree(gchar) *user_data = NULL;
        autofree(gchar) *xdg_dirs = NULL;
        autofree(gstrv) *xdg_parts = NULL;
        GSList *candidates = NULL;
        guint i = 0;

        user_data = g_strdup(g_get_user_data_dir());
        xdg_dirs = g_strdup(g_getenv("XDG_DATA_DIRS") ? g_getenv("XDG_DATA_DIRS")
                                                    : "/usr/local/share:/usr/share");
        xdg_parts = g_strsplit(xdg_dirs, ":", -1);

        for (i = 0; xdg_parts[i] != NULL; i++) {
                candidates = g_slist_append(candidates,
                                           g_build_filename(xdg_parts[i], "applications", NULL));
        }

        /* Flatpak exports its desktop files outside the regular data dirs */
        candidates = g_slist_append(candidates,
                                   g_build_filename(user_data, "flatpak/exports/share/applications",
                                                   NULL));
        candidates = g_slist_append(candidates, g_strdup("/var/lib/flatpak/exports/share/applications"));
        candidates = g_slist_append(candidates, g_build_filename(user_data, "applications", NULL));

        for (GSList *elem = candidates; elem; elem = elem->next) {
                brisk_apps_backend_watch_one_dir(self, elem->data);
                g_free(elem->data);
        }
        g_slist_free(candidates);
}

static void brisk_apps_backend_dir_changed(__brisk_unused__ GFileMonitor *fm,
                                           __brisk_unused__ GFile *file,
                                           __brisk_unused__ GFile *other,
                                           __brisk_unused__ GFileMonitorEvent event,
                                           BriskAppsBackend *self)
{
        /* Same path as the app info monitor: debounce, then rebuild */
        brisk_apps_backend_changed(self, NULL);
}

/**
 * Reset the pending sections
 */
static inline void brisk_apps_backend_reset_pending(BriskAppsBackend *self)
{
        if (!self->pending_sections) {
                return;
        }
        /* We use floating references, don't unref them */
        g_slist_free(self->pending_sections);
        self->pending_sections = NULL;
}

/**
 * Tell the frontends what we are
 */
static unsigned int brisk_apps_backend_get_flags(__brisk_unused__ BriskBackend *backend)
{
        return BRISK_BACKEND_SOURCE;
}

static const gchar *brisk_apps_backend_get_id(__brisk_unused__ BriskBackend *backend)
{
        return "apps";
}

static const gchar *brisk_apps_backend_get_display_name(__brisk_unused__ BriskBackend *backend)
{
        return _("Applications");
}

typedef struct {
        GSimpleAction *uninstall;
        GSimpleAction *updates;
        GCancellable *cancellable;
        GActionGroup *group;
        BriskAppOwner owner;
} BriskPendingOwner;

static void brisk_apps_backend_owner_found(BriskAppOwner *owner, gpointer user_data)
{
        BriskPendingOwner *po = user_data;

        po->owner = *owner;
        owner->id = NULL;
        owner->scope = NULL;

        if (owner->kind != BRISK_APP_OWNER_NONE) {
                if (po->uninstall) {
                        g_simple_action_set_enabled(po->uninstall, TRUE);
                }
                if (po->updates) {
                        g_simple_action_set_enabled(po->updates, TRUE);
                }
        }
        g_object_set_data(G_OBJECT(po->group), "__pending-owner", NULL);
        g_object_unref(po->cancellable);
        g_object_unref(po->group);
        g_free(po->owner.id);
        g_free(po->owner.scope);
        brisk_app_owner_free(owner);
        g_free(po);
}

void brisk_apps_backend_cancel_pending_owner(GActionGroup *group)
{
        BriskPendingOwner *po = g_object_get_data(G_OBJECT(group), "__pending-owner");

        /* The owner lookup callback owns and frees po; here we only cancel so
         * a closed menu does not leave a lookup running. */
        if (po) {
                g_cancellable_cancel(po->cancellable);
        }
}

static GMenu *brisk_apps_backend_get_item_actions(BriskBackend *backend, BriskItem *item,
                                                  GActionGroup *group)
{
        static const struct {
                const gchar *id;
                const gchar *label;
                BriskAppAction action;
                gboolean needs_owner;
                gboolean needs_custom_icon;
        } app_actions[] = {
                { "properties", N_("_Properties"), BRISK_APP_ACTION_PROPERTIES, FALSE, FALSE },
                { "uninstall", N_("_Uninstall"), BRISK_APP_ACTION_UNINSTALL, TRUE, FALSE },
                { "check-updates", N_("Check for _Updates"), BRISK_APP_ACTION_CHECK_UPDATES,
                  TRUE, FALSE },
                { "change-icon", N_("Change _Icon"), BRISK_APP_ACTION_CHANGE_ICON, FALSE, FALSE },
                { "restore-icon", N_("Restore _Default Icon"), BRISK_APP_ACTION_RESTORE_ICON,
                  FALSE, TRUE },
        };
        GMenu *ret = NULL;
        GDesktopAppInfo *info = NULL;

        ret = g_menu_new();

        info = g_desktop_app_info_new(brisk_item_get_id(item));
        if (!info) {
                return ret;
        }
        const gchar *const *actions = g_desktop_app_info_list_actions(info);

        for (guint i = 0; i < g_strv_length((gstrv *)actions); i++) {
                autofree(gchar) *action_id = NULL;
                autofree(gchar) *menu_id = NULL;
                const gchar *action_name = NULL;
                autofree(GSimpleAction) *action = NULL;

                action_id = g_strdup_printf("apps.action-%d", i);
                menu_id = g_strdup_printf("brisk-context-items.%s", action_id);
                action_name = g_desktop_app_info_get_action_name(info, actions[i]);

                /* Make the action now */
                action = g_simple_action_new(action_id, NULL);
                g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(action));

                g_object_set_data_full(G_OBJECT(action),
                                       "__aname",
                                       (gpointer)g_strdup(actions[i]),
                                       g_free);
                g_object_set_data_full(G_OBJECT(action),
                                       "__appinfo",
                                       (gpointer)g_object_ref(info),
                                       g_object_unref);
                g_signal_connect(action,
                                 "activate",
                                 G_CALLBACK(brisk_apps_backend_launch_action),
                                 backend);

                /* whack it in the menu */
                g_menu_append(ret, action_name, menu_id);
        }

        const gchar *desktop_file = g_desktop_app_info_get_filename(info);
        if (desktop_file) {
                gboolean has_custom_icon = brisk_app_actions_has_custom_icon(desktop_file);
                BriskPendingOwner *po = g_new0(BriskPendingOwner, 1);

                po->cancellable = g_cancellable_new();
                /* The lookup answers asynchronously and can land after the
                 * menu's action group is gone; hold a reference until it does
                 * and drop it in the owner-found callback. */
                po->group = G_ACTION_GROUP(g_object_ref(group));

                for (guint i = 0; i < G_N_ELEMENTS(app_actions); i++) {
                        autofree(gchar) *action_id = NULL;
                        autofree(gchar) *menu_id = NULL;
                        autofree(GSimpleAction) *action = NULL;

                        if (app_actions[i].needs_custom_icon && !has_custom_icon) {
                                continue;
                        }

                        action_id = g_strdup_printf("apps.spaced-%s", app_actions[i].id);
                        menu_id = g_strdup_printf("brisk-context-items.%s", action_id);
                        action = g_simple_action_new(action_id, NULL);
                        g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(action));
                        g_object_set_data(G_OBJECT(action),
                                          "__app-action",
                                          GINT_TO_POINTER(app_actions[i].action));
                        g_object_set_data_full(G_OBJECT(action),
                                               "__desktop-file",
                                               g_strdup(desktop_file),
                                               g_free);
                        g_signal_connect(action,
                                         "activate",
                                         G_CALLBACK(brisk_apps_backend_launch_app_action),
                                         backend);

                        if (app_actions[i].needs_owner) {
                                /* Disabled until the async owner lookup answers */
                                g_simple_action_set_enabled(action, FALSE);
                                if (g_strcmp0(app_actions[i].id, "uninstall") == 0) {
                                        po->uninstall = action;
                                } else if (g_strcmp0(app_actions[i].id, "check-updates") == 0) {
                                        po->updates = action;
                                }
                        }
                        g_menu_append(ret, _(app_actions[i].label), menu_id);
                }

                g_object_set_data(G_OBJECT(group), "__pending-owner", po);
                brisk_app_actions_find_owner_async(desktop_file, po->cancellable,
                                                  brisk_apps_backend_owner_found, po);
        }

        g_object_unref(info);

        return ret;
}

/**
 * brisk_apps_backend_dispose:
 *
 * Clean up a BriskAppsBackend instance
 */
static void brisk_apps_backend_dispose(GObject *obj)
{
        BriskAppsBackend *self = BRISK_APPS_BACKEND(obj);

        if (self->idle_source_id > 0) {
                g_source_remove(self->idle_source_id);
                self->idle_source_id = 0;
        }
        if (self->monitor_source_id > 0) {
                g_source_remove(self->monitor_source_id);
                self->monitor_source_id = 0;
        }
        if (self->monitor) {
                g_signal_handler_disconnect(self->monitor, self->monitor_handler_id);
        }
        g_clear_object(&self->monitor);
        brisk_apps_backend_unwatch_app_dirs(self);
        brisk_apps_backend_reset_pending(self);

        G_OBJECT_CLASS(brisk_apps_backend_parent_class)->dispose(obj);
}

/**
 * brisk_apps_backend_class_init:
 *
 * Handle class initialisation
 */
static void brisk_apps_backend_class_init(BriskAppsBackendClass *klazz)
{
        GObjectClass *obj_class = G_OBJECT_CLASS(klazz);
        BriskBackendClass *b_class = BRISK_BACKEND_CLASS(klazz);

        /* Backend vtable hookup */
        b_class->get_flags = brisk_apps_backend_get_flags;
        b_class->get_id = brisk_apps_backend_get_id;
        b_class->get_display_name = brisk_apps_backend_get_display_name;
        b_class->load = brisk_apps_backend_load;
        b_class->get_item_actions = brisk_apps_backend_get_item_actions;

        /* gobject vtable hookup */
        obj_class->dispose = brisk_apps_backend_dispose;
}

/**
 * brisk_apps_backend_init:
 *
 * Handle construction of the BriskAppsBackend
 */
static void brisk_apps_backend_init(BriskAppsBackend *self)
{
        self->monitor = g_app_info_monitor_get();
        self->monitor_handler_id = g_signal_connect_swapped(self->monitor,
                                                             "changed",
                                                             G_CALLBACK(brisk_apps_backend_changed),
                                                             self);
}

/**
 * brisk_apps_backend_changed:
 *
 * The application availability has now changed due to some on disk alteration.
 * Schedule an update to rebuild the menus
 */
static void brisk_apps_backend_changed(BriskAppsBackend *self, __brisk_unused__ gpointer v)
{
        /* Not interested until we're loaded. */
        if (!self->loaded) {
                return;
        }

        /* Push the change back until the very last event, wait 2 seconds and process it */
        if (self->monitor_source_id > 0) {
                g_source_remove(self->monitor_source_id);
                self->monitor_source_id = 0;
        }

        self->monitor_source_id = g_timeout_add_full(G_PRIORITY_LOW,
                                                     BRISK_RELOAD_TIME,
                                                     (GSourceFunc)brisk_apps_backend_reload,
                                                     self,
                                                     NULL);
}

/**
 * Alphabetically sort the section list once it has been populated
 */
static gint brisk_apps_backend_sort_section(gconstpointer a, gconstpointer b)
{
        return g_ascii_strcasecmp(brisk_section_get_name((BriskSection *)a),
                                  brisk_section_get_name((BriskSection *)b));
}

/**
 *
 * brisk_apps_backend_init_menus:
 *
 * Handle menu loading, also a handy idle callback function.
 */
static gboolean brisk_apps_backend_init_menus(BriskAppsBackend *self)
{
        /* Nested menus flatten into the same top-level section. Keep this
         * index local to one load so refreshes start with a clean slate. */
        GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

        /* This idle source runs once; forget its id so dispose will not try to
         * remove an already-removed source. */
        self->idle_source_id = 0;

        brisk_apps_backend_reset_pending(self);

        /* Now load them again */
        if (!brisk_apps_backend_build_from_tree(self, APPS_MENU_ID, seen)) {
                g_warning("Failed to load required apps menu id: %s", APPS_MENU_ID);
        }

        if (!brisk_apps_backend_build_from_tree(self, SETTINGS_MENU_ID, seen)) {
                g_warning("Failed to load settings menu id: %s", SETTINGS_MENU_ID);
        }

        g_hash_table_unref(seen);

        /* Sort before display */
        self->pending_sections =
            g_slist_sort(self->pending_sections, brisk_apps_backend_sort_section);

        for (GSList *elem = self->pending_sections; elem; elem = elem->next) {
                BriskSection *section = elem->data;
                brisk_backend_section_added(BRISK_BACKEND(self), section);
        }

        brisk_apps_backend_reset_pending(self);

        /* Prevent further runs */
        return G_SOURCE_REMOVE;
}

/**
 * brisk_apps_backend_reload:
 *
 * Timeout callback initiated from a changed event, in which we reset our
 * backend controller and re-init the menus once more.
 */
static gboolean brisk_apps_backend_reload(BriskAppsBackend *self)
{
        if (self->monitor_source_id < 1) {
                return G_SOURCE_REMOVE;
        }

        /* The GAppInfoMonitor fires one spurious "changed" as its cache is
         * first built, which schedules a reload right after the menu opens.
         * That first reload is redundant (init_menus already built the list),
         * so do not hide the menu for it; later, genuine changes still do. */
        if (self->startup) {
                self->startup = FALSE;
        } else {
                /* First things first, hide the menu to avoid reseting on a live list */
                brisk_backend_hide_menu(BRISK_BACKEND(self));
        }

        /* Then, reset everything we own */
        brisk_backend_reset(BRISK_BACKEND(self));

        /* Refresh the app list before rebuilding, so directories that appeared
         * while we were down are in the list we build the menu from */
        self->monitor_source_id = 0;
        brisk_apps_backend_reset_monitor();

        /* Now we can recreate the menu items */
        brisk_apps_backend_init_menus(self);

        /* Directories that appeared while we were down are now watchable directly */
        brisk_apps_backend_unwatch_app_dirs(self);
        brisk_apps_backend_watch_app_dirs(self);
        return G_SOURCE_REMOVE;
}

/**
 * brisk_apps_backend_launch_action:
 *
 * Launch a GDesktopAppInfo action.
 */
static void brisk_apps_backend_launch_action(GSimpleAction *action,
                                             __brisk_unused__ GVariant *parameter,
                                             BriskBackend *backend)
{
        GDesktopAppInfo *app_info = g_object_get_data(G_OBJECT(action), "__appinfo");
        const gchar *action_name = g_object_get_data(G_OBJECT(action), "__aname");
        g_assert(app_info != NULL);
        brisk_backend_hide_menu(backend);
        g_desktop_app_info_launch_action(app_info, action_name, NULL);
}

/**
 * brisk_apps_backend_launch_app_action:
 *
 * Perform one of the menu's own application actions on a desktop file.
 */
static void brisk_apps_backend_launch_app_action(GSimpleAction *action,
                                                 __brisk_unused__ GVariant *parameter,
                                                 BriskBackend *backend)
{
        BriskAppAction app_action =
            GPOINTER_TO_INT(g_object_get_data(G_OBJECT(action), "__app-action"));
        const gchar *desktop_file = g_object_get_data(G_OBJECT(action), "__desktop-file");

        g_assert(desktop_file != NULL);
        brisk_backend_hide_menu(backend);
        brisk_app_actions_run(app_action, desktop_file);
}

/**
 * brisk_apps_backend_load:
 *
 * Begin loading menu structures and fire off the first scheduled adds to the
 * menu.
 */
static gboolean brisk_apps_backend_load(BriskBackend *backend)
{
        BriskAppsBackend *self = NULL;

        self = BRISK_APPS_BACKEND(backend);

        /* Unblock monitor */
        self->loaded = TRUE;
        self->startup = TRUE;

        /* Load ourselves a bit later */
        self->idle_source_id = g_idle_add_full(G_PRIORITY_LOW,
                                               (GSourceFunc)brisk_apps_backend_init_menus,
                                               self,
                                               NULL);

        /* Allow the monitor to now work */
        brisk_apps_backend_reset_monitor();
        brisk_apps_backend_watch_app_dirs(self);

        return TRUE;
}

/**
 * brisk_apps_backend_build_from_tree:
 *
 * Begin building content using the given tree ID, cleaning up once it's done.
 */
static gboolean brisk_apps_backend_build_from_tree(BriskAppsBackend *self, const gchar *menu_id,
                                                GHashTable *seen)
{
        autofree(MateMenuTree) *tree = NULL;
        autofree(MateMenuTreeDirectory) *dir = NULL;
        autofree(GError) *error = NULL;

        tree = matemenu_tree_new(menu_id, MATEMENU_TREE_FLAGS_NONE);
        if (!tree) {
                return FALSE;
        }

        if (!matemenu_tree_load_sync(tree, &error)) {
                g_message("Failed to load tree: %s", error->message);
                return FALSE;
        }

        dir = matemenu_tree_get_root_directory(tree);
        if (!dir) {
                return FALSE;
        }
        brisk_apps_backend_recurse_root(self, dir, dir, seen);
        return TRUE;
}

/**
 * Return a section ID to help with matching.
 *
 * In all cases we only use the root level section name, as we forbid
 * nested sections
 */
static gchar *brisk_apps_backend_get_entry_section(MateMenuTreeDirectory *parent,
                                                   MateMenuTreeEntry *entry)
{
        autofree(gchar) *root_id = matemenu_tree_directory_make_path(parent, entry);
        gchar **split = g_strsplit(root_id, "/", 5);
        gchar *ret = g_strdup_printf("%s.mate-directory", split[1]);
        g_strfreev(split);
        return ret;
}

/**
 * brisk_apps_backend_recurse_root:
 *
 * Walk the directory and construct sections/items for every directory/entry
 * that we encounter.
 */
static void brisk_apps_backend_recurse_root(BriskAppsBackend *self,
                                            MateMenuTreeDirectory *directory,
                                            MateMenuTreeDirectory *root, GHashTable *seen)
{
        autofree(MateMenuTreeIter) *iter = NULL;
        MateMenuTreeItemType type;

        iter = matemenu_tree_directory_iter(directory);

        /* Iterate the root tree */
        while ((type = matemenu_tree_iter_next(iter)) != MATEMENU_TREE_ITEM_INVALID) {
                switch (type) {
                case MATEMENU_TREE_ITEM_DIRECTORY: {
                        autofree(MateMenuTreeDirectory) *dir =
                            matemenu_tree_iter_get_directory(iter);
                        autofree(MateMenuTreeDirectory) *parent = NULL;
                        autofree(MateMenuTreeIter) *children = NULL;
                        BriskSection *section = NULL;

                        parent = matemenu_tree_directory_get_parent(dir);
                        /* Nested menus basically only happen in mate-settings.menu */
                        if (parent != root) {
                                goto recurse_root;
                        }

                        children = matemenu_tree_directory_iter(dir);

                        /* Skip empty sections entirely */
                        if (matemenu_tree_iter_next(children) == MATEMENU_TREE_ITEM_INVALID) {
                                continue;
                        }

                        /* If signal subscribers wish to keep it, they can ref it
                         * We won't emit this until we're done building the section
                         * list */
                        section = brisk_apps_section_new(dir);
                        self->pending_sections = g_slist_append(self->pending_sections, section);

                recurse_root:
                        /* Descend into the section */
                        brisk_apps_backend_recurse_root(self, dir, root, seen);
                } break;
                case MATEMENU_TREE_ITEM_ENTRY: {
                        autofree(MateMenuTreeEntry) *entry = matemenu_tree_iter_get_entry(iter);
                        autofree(GDesktopAppInfo) *info = NULL;
                        const gchar *desktop_file = NULL;
                        BriskItem *app_item = NULL;
                        autofree(gchar) *section_id = NULL;

                        desktop_file = matemenu_tree_entry_get_desktop_file_path(entry);

                        /* idk */
                        if (!desktop_file) {
                                break;
                        }

                        section_id = brisk_apps_backend_get_entry_section(directory, entry);

                        /* Section IDs come from a single path component. */
                        if (!g_hash_table_add(seen, g_strconcat(section_id, "/", desktop_file, NULL))) {
                                break;
                        }

                        /* Must have a desktop file */
                        info = g_desktop_app_info_new_from_filename(desktop_file);
                        if (!info) {
                                break;
                        }
                        /* If signal subscribers wish to keep it, they can ref it */
                        app_item = brisk_apps_item_new(info, section_id);
                        brisk_backend_item_added(BRISK_BACKEND(self), app_item);
                } break;
                default:
                        break;
                }
        }
}

/**
 * brisk_apps_backend_new:
 *
 * Return a newly created BriskAppsBackend
 */
BriskBackend *brisk_apps_backend_new(void)
{
        return g_object_new(BRISK_TYPE_APPS_BACKEND, NULL);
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
