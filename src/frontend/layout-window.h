/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include "menu-private.h"

typedef struct {
        const gchar *id;
        gint width, height;
        guint columns;
        GtkPositionType categories;
        gboolean search_bottom, centered, places, rail, raised;
} BriskLayout;

typedef struct {
        BriskMenuWindow parent;
        const BriskLayout *layout;
        GtkWidget *apps, *apps_scroll, *categories_scroll;
        GtkWidget *body, *footer, *rail, *rail_apps;
        guint rail_refresh_id;
} BriskLayoutWindow;
typedef struct { BriskMenuWindowClass parent_class; } BriskLayoutWindowClass;

#define BRISK_TYPE_LAYOUT_WINDOW (brisk_layout_window_get_type())
#define BRISK_LAYOUT_WINDOW(o) (G_TYPE_CHECK_INSTANCE_CAST((o), BRISK_TYPE_LAYOUT_WINDOW, BriskLayoutWindow))
GType brisk_layout_window_get_type(void);
const BriskLayout *brisk_layout_lookup(const gchar *id);
BriskMenuWindow *brisk_layout_window_new(GtkWidget *relative_to);
