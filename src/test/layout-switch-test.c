/* SPDX-License-Identifier: GPL-2.0-or-later
 * A theme switch changes the layout while the menu is open: the applet hides
 * and destroys the window and builds the next one (spaced#619). On the 1.27
 * live system brisk-menu died going from Ubuntu's or Launchpad's full-screen
 * grid to the next layout. Replays the applet's sequence for every pair.
 */
#include "layout-window.h"
#include "classic/classic-window.h"
#include "brisk-resources.h"

static void pump(gint ms)
{
        gint64 end = g_get_monotonic_time() + ms * 1000;
        while (g_get_monotonic_time() < end) {
                while (gtk_events_pending()) gtk_main_iteration();
                g_usleep(5000);
        }
}

static GtkWidget *open_menu(GtkWidget *panel, GSettings *settings, const gchar *layout)
{
        g_assert_true(g_settings_set_string(settings, "layout", layout));
        BriskMenuWindow *menu = g_str_equal(layout, "default") ?
                brisk_classic_window_new(panel) : brisk_layout_window_new(panel);
        brisk_menu_window_load_menus(menu);
        brisk_menu_window_pump_settings(menu);
        brisk_menu_window_set_parent_position(menu, GTK_POS_BOTTOM);
        brisk_menu_window_update_screen_position(menu);
        gtk_widget_show(GTK_WIDGET(menu));
        pump(250);
        g_assert_true(gtk_widget_get_visible(GTK_WIDGET(menu)));
        return GTK_WIDGET(menu);
}

int main(int argc, char **argv)
{
        gtk_init(&argc, &argv);
        brisk_resources_register_resource();
        GSettings *settings = g_settings_new("com.solus-project.brisk-menu");
        g_settings_set_string(settings, "hot-key", "");
        GtkWidget *panel = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_default_size(GTK_WINDOW(panel), 800, 30);
        gtk_widget_show(panel); pump(100);
        /* The theme order of the 1.27 screenshot run, then every layout after
         * a full-screen one. */
        const gchar *order[] = {"winxp", "win7", "win11", "macos", "ubuntu", "mint", "macos", "default",
                                "ubuntu", "win311", "macos", "android", "ubuntu", "geoworks", NULL};
        GtkWidget *menu = open_menu(panel, settings, order[0]);
        for (guint i = 1; order[i]; i++) {
                /* As brisk_menu_applet_settings_changed() does for "layout". */
                gtk_widget_hide(menu);
                gtk_widget_destroy(menu);
                pump(50);
                menu = open_menu(panel, settings, order[i]);
        }
        gtk_widget_destroy(menu); gtk_widget_destroy(panel); g_object_unref(settings);
        pump(50);
        return 0;
}
