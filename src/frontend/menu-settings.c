/*
 * This file is part of brisk-menu.
 *
 * Copyright © 2016-2020 Brisk Menu Developers
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "util.h"

#include <stdlib.h>

BRISK_BEGIN_PEDANTIC
#include "menu-private.h"
BRISK_END_PEDANTIC

static void brisk_menu_window_settings_changed(GSettings *settings, const gchar *key,
                                              __brisk_unused__ gpointer v);
static void brisk_menu_window_apply_dark_theme(__brisk_unused__ GSettings *settings,
                                              __brisk_unused__ const gchar *key,
                                              __brisk_unused__ gpointer v);

extern BriskMenuWindow * BriskMenuWindowInstance;

/**
 * brisk_menu_dark_theme_is_dark:
 *
 * The dark variant to use for the menu. "auto" follows the dark setting of
 * the GTK theme; "true" and "false" force the variant. Handles the upgrade
 * from the old boolean schema: GSettings coerces a stored boolean to the
 * string "true" or "false" that the new schema expects.
 */
gboolean brisk_menu_dark_theme_is_dark(GSettings *settings)
{
        autofree(gchar) *mode = NULL;
        GtkSettings *gtk_settings = NULL;
        gboolean prefer_dark = FALSE;

        mode = g_settings_get_string(settings, "dark-theme");

        if (g_str_equal(mode, "auto")) {
                gtk_settings = gtk_settings_get_default();
                g_object_get(gtk_settings, "gtk-application-prefer-dark-theme", &prefer_dark, NULL);
                return prefer_dark;
        }

        return g_str_equal(mode, "true");
}

static void brisk_menu_window_apply_dark_theme(GSettings *settings,
                                               __brisk_unused__ const gchar *key,
                                               __brisk_unused__ gpointer v)
{
        GtkSettings *gtk_settings = NULL;
        gboolean prefer_dark = FALSE;
        gboolean is_dark = FALSE;

        gtk_settings = gtk_settings_get_default();
        g_object_get(gtk_settings, "gtk-application-prefer-dark-theme", &prefer_dark, NULL);

        is_dark = brisk_menu_dark_theme_is_dark(settings);
        if (is_dark != prefer_dark) {
                g_object_set(gtk_settings,
                             "gtk-application-prefer-dark-theme",
                             is_dark,
                             NULL);
        }
}

void brisk_menu_window_init_settings(BriskMenuWindow *self)
{
        self->settings = g_settings_new("com.solus-project.brisk-menu");
        self->position = GTK_POS_TOP;

        /* Make dark-theme work, including the "auto" value that follows the
         * GTK theme's dark setting by itself */
        g_signal_connect(self->settings,
                         "changed::dark-theme",
                         G_CALLBACK(brisk_menu_window_apply_dark_theme),
                         self);
        brisk_menu_window_apply_dark_theme(self->settings, "dark-theme", self);

        g_signal_connect(self->settings,
                         "changed",
                         G_CALLBACK(brisk_menu_window_settings_changed),
                         self);
}

void brisk_menu_window_pump_settings(BriskMenuWindow *self)
{
        brisk_menu_window_settings_changed(self->settings, "search-position", self);
        brisk_menu_window_settings_changed(self->settings, "rollover-activate", self);
        brisk_menu_window_settings_changed(self->settings, "hot-key", self);
}

static void brisk_menu_window_settings_changed(GSettings *settings, const gchar *key,
                                              __brisk_unused__ gpointer v)
{
        BriskMenuWindow *self = BriskMenuWindowInstance;
        autofree(gchar) *value = NULL;

        if (g_str_equal(key, "search-position")) {
                self->search_position = g_settings_get_enum(settings, key);
                brisk_menu_window_update_search(self);
                return;
        } else if (g_str_equal(key, "rollover-activate")) {
                self->rollover = g_settings_get_boolean(settings, key);
        } else if (g_str_equal(key, "hot-key")) {
                value = g_settings_get_string(settings, key);
                brisk_menu_window_update_hotkey(self, value);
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
