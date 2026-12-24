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
#include "classic/sidebar-scroller.h"
#include <gtk/gtk.h>
#include <string.h>
BRISK_END_PEDANTIC

static guint origin_criticals = 0;

static void count_criticals(__brisk_unused__ const gchar *domain, GLogLevelFlags level,
                            const gchar *message, __brisk_unused__ gpointer v)
{
        if ((level & G_LOG_LEVEL_CRITICAL) != 0 && message != NULL &&
            strstr(message, "gdk_window_get_origin") != NULL) {
                origin_criticals++;
        }
}

int main(int argc, char **argv)
{
        GtkWidget *scroller = NULL;
        GtkWidget *child = NULL;
        gint min_height = 0, nat_height = 0;

        gtk_init(&argc, &argv);
        /* GDK logs its criticals under the "Gdk" domain, which GTK may have
         * claimed before we installed ours. */
        g_log_set_handler(NULL, G_LOG_LEVEL_CRITICAL, count_criticals, NULL);
        g_log_set_handler("Gdk", G_LOG_LEVEL_CRITICAL, count_criticals, NULL);

        scroller = brisk_menu_sidebar_scroller_new();
        child = gtk_label_new("x");
        gtk_container_add(GTK_CONTAINER(scroller), child);

        /* The scroller measures itself during size negotiation, before GTK
         * has given it a window of its own. */
        GTK_WIDGET_CLASS(g_type_class_peek(BRISK_TYPE_MENU_SIDEBAR_SCROLLER))->get_preferred_height(
            GTK_WIDGET(scroller), &min_height, &nat_height);

        if (origin_criticals != 0) {
                fprintf(stderr, "%d gdk_window_get_origin criticals on an unrealized scroller\n",
                        origin_criticals);
                return 1;
        }

        g_object_ref_sink(scroller);
        g_object_unref(scroller);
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