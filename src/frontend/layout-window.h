/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include "menu-private.h"

typedef struct {
        const gchar *id;
        gint width, height;
        guint columns;
        GtkPositionType categories;
        gboolean search_bottom, centered, places, rail, raised;
        /* Closer to the originals (spaced#619 review against reference screenshots):
         * fullscreen: Launchpad and GNOME's app grid fill the work area, no
         *   categories or session bar; start_menu: the Windows XP/7 Start menu
         *   (pinned apps, "All Programs", places with icons, labelled session
         *   buttons, search in the bottom bar); heading: a title over the grid
         *   with an "All apps" switch instead of a category bar (Windows 11). */
        gboolean fullscreen, start_menu;
        const gchar *heading;
} BriskLayout;

static inline gboolean brisk_layout_has_categories(const BriskLayout *p)
{
        return !p->fullscreen && !p->start_menu && !p->heading;
}

static inline gboolean brisk_layout_has_footer(const BriskLayout *p)
{
        return !p->fullscreen && !p->rail;
}

typedef struct {
        BriskMenuWindow parent;
        const BriskLayout *layout;
        GtkWidget *apps, *apps_scroll, *categories_scroll, *first_column;
        GtkWidget *body, *footer, *rail, *rail_apps, *all_button, *heading;
        guint rail_refresh_id;
        gint icon_size;
} BriskLayoutWindow;
typedef struct { BriskMenuWindowClass parent_class; } BriskLayoutWindowClass;

#define BRISK_TYPE_LAYOUT_WINDOW (brisk_layout_window_get_type())
#define BRISK_LAYOUT_WINDOW(o) (G_TYPE_CHECK_INSTANCE_CAST((o), BRISK_TYPE_LAYOUT_WINDOW, BriskLayoutWindow))
GType brisk_layout_window_get_type(void);
const BriskLayout *brisk_layout_lookup(const gchar *id);
BriskMenuWindow *brisk_layout_window_new(GtkWidget *relative_to);
