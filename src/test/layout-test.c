/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "layout-window.h"
#include "classic/classic-window.h"
#include "brisk-resources.h"
#include "favourites/favourites-backend.h"
#include <glib/gstdio.h>

static void pump(gint ms)
{
        gint64 end = g_get_monotonic_time() + ms * 1000;
        do {
                while (g_main_context_pending(NULL)) g_main_context_iteration(NULL, FALSE);
                g_usleep(1000);
        } while (g_get_monotonic_time() < end);
}

static GList *visible_rows(GtkWidget *apps)
{
        GList *all = gtk_container_get_children(GTK_CONTAINER(apps)), *visible = NULL;
        for (GList *p = all; p; p = p->next)
                if (gtk_widget_get_visible(p->data) && gtk_widget_get_child_visible(p->data))
                        visible = g_list_append(visible, p->data);
        g_list_free(all);
        return visible;
}

static void count_rows(GtkWidget *apps, guint expected)
{
        pump(50);
        GList *rows = visible_rows(apps);
        g_assert_cmpuint(g_list_length(rows), ==, expected);
        g_list_free(rows);
}

static void count_rail(BriskMenuWindow *base, guint expected)
{
        if (!G_TYPE_CHECK_INSTANCE_TYPE(base, BRISK_TYPE_LAYOUT_WINDOW)) return;
        GtkWidget *rail = BRISK_LAYOUT_WINDOW(base)->rail_apps;
        if (!rail) return;
        GList *buttons = gtk_container_get_children(GTK_CONTAINER(rail));
        g_assert_cmpuint(g_list_length(buttons), ==, expected);
        g_list_free(buttons);
}

/* The first four favorites as saved, as listed, and in Mint's rail. */
static void check_order(BriskMenuWindow *base, GtkWidget *apps, GSettings *settings, const gchar *ids)
{
        gchar **want = g_strsplit(ids, " ", -1), **saved = g_settings_get_strv(settings, "favourites");
        pump(50);
        GtkWidget *rail = G_TYPE_CHECK_INSTANCE_TYPE(base, BRISK_TYPE_LAYOUT_WINDOW) ?
                BRISK_LAYOUT_WINDOW(base)->rail_apps : NULL;
        GList *rows = visible_rows(apps);
        GList *buttons = rail ? gtk_container_get_children(GTK_CONTAINER(rail)) : NULL;
        gboolean own_order = !g_strcmp0(brisk_section_get_id(base->active_section), "favourites:main") ||
                !g_strcmp0(brisk_section_get_backend_id(base->active_section), "favourites");
        for (guint i = 0; want[i]; i++) {
                BriskItem *item = NULL;
                g_assert_cmpstr(saved[i], ==, want[i]);
                if (own_order) {
                        g_object_get(gtk_bin_get_child(GTK_BIN(g_list_nth_data(rows, i))), "item", &item, NULL);
                        g_assert_cmpstr(brisk_item_get_id(item), ==, want[i]);
                }
                if (!rail) continue;
                g_object_get(g_list_nth_data(buttons, i), "item", &item, NULL);
                g_assert_cmpstr(brisk_item_get_id(item), ==, want[i]);
        }
        g_list_free(rows); g_list_free(buttons); g_strfreev(saved); g_strfreev(want);
}

/* All coordinates are relative to the popup, independent of scale factor. */
static GdkRectangle rect(GtkWidget *widget, GtkWidget *window)
{
        GdkRectangle r;
        g_assert_true(gtk_widget_translate_coordinates(widget, window, 0, 0, &r.x, &r.y));
        r.width = gtk_widget_get_allocated_width(widget);
        r.height = gtk_widget_get_allocated_height(widget);
        g_assert_cmpint(r.width, >, 0);
        g_assert_cmpint(r.height, >, 0);
        g_assert_cmpint(r.x, >=, 0);
        g_assert_cmpint(r.y, >=, 0);
        g_assert_cmpint(r.x + r.width, <=, gtk_widget_get_allocated_width(window));
        g_assert_cmpint(r.y + r.height, <=, gtk_widget_get_allocated_height(window));
        return r;
}

/* The session bar offers this action, in full view. Windows XP calls it "Log Off". */
static void has_session_button(BriskLayoutWindow *view, GtkWidget *window, const gchar *name, const gchar *other)
{
        GtkWidget *box = view->rail ? view->rail : view->footer;
        GList *children = gtk_container_get_children(GTK_CONTAINER(box));
        gboolean found = FALSE;
        for (GList *c = children; c; c = c->next) {
                g_autofree gchar *tip = GTK_IS_BUTTON(c->data) ? gtk_widget_get_tooltip_text(c->data) : NULL;
                if (!tip || (g_strcmp0(tip, name) && g_strcmp0(tip, other))) continue;
                rect(c->data, window);
                found = TRUE;
        }
        g_list_free(children);
        if (!found) g_error("The %s menu has no \"%s\"", view->layout->id, name);
}

static void record(GString *out, const gchar *name, GdkRectangle r)
{
        g_string_append_printf(out, "\"%s\": [%d,%d,%d,%d],\n", name, r.x, r.y, r.width, r.height);
}

static void geometry(BriskMenuWindow *base, GtkWidget *apps, GtkWidget *scroll,
                     GtkWidget *categories, const gchar *output)
{
        GtkWidget *window = GTK_WIDGET(base);
        GdkRectangle search = rect(base->search, window), area = rect(scroll, window);
        gboolean has_categories = !G_TYPE_CHECK_INSTANCE_TYPE(base, BRISK_TYPE_LAYOUT_WINDOW) ||
                brisk_layout_has_categories(BRISK_LAYOUT_WINDOW(base)->layout);
        GdkRectangle cats = {0, 0, 0, 0};
        if (has_categories) cats = rect(categories, window);
        else g_assert_false(gtk_widget_get_mapped(categories));
        GList *rows = visible_rows(apps);
        g_assert_nonnull(rows);
        GdkRectangle first = rect(rows->data, window);
        GString *report = g_string_new("{\n");
        record(report, "search", search); record(report, "applications", area);
        record(report, "categories", cats); record(report, "first_app", first);
        if (G_TYPE_CHECK_INSTANCE_TYPE(base, BRISK_TYPE_LAYOUT_WINDOW)) {
                BriskLayoutWindow *view = BRISK_LAYOUT_WINDOW(base);
                const BriskLayout *p = view->layout;
                if (p->search_bottom) g_assert_cmpint(search.y, >=, area.y + area.height);
                else g_assert_cmpint(search.y + search.height, <=, area.y);
                if (has_categories) switch (p->categories) {
                case GTK_POS_LEFT: g_assert_cmpint(cats.x + cats.width, <=, area.x); break;
                case GTK_POS_RIGHT: g_assert_cmpint(cats.x, >=, area.x + area.width); break;
                case GTK_POS_TOP: g_assert_cmpint(cats.y + cats.height, <=, area.y); break;
                case GTK_POS_BOTTOM: g_assert_cmpint(cats.y, >=, area.y + area.height); break;
                }
                if (brisk_layout_has_footer(p)) {
                        GdkRectangle footer = rect(view->footer, window);
                        g_assert_cmpint(footer.y, >=, area.y + area.height);
                        record(report, "session", footer);
                } else g_assert_false(gtk_widget_get_mapped(view->footer));
                if (view->rail || brisk_layout_has_footer(p)) {
                        has_session_button(view, window, "Log out", "Log Off");
                        has_session_button(view, window, "Shut down", "Turn Off Computer");
                }
                if (view->all_button) record(report, "all_apps", rect(view->all_button, window));
                if (view->rail) {
                        GdkRectangle rail = rect(view->rail, window);
                        g_assert_cmpint(rail.x + rail.width, <=, cats.x);
                        record(report, "favorites_rail", rail);
                        GList *buttons = gtk_container_get_children(GTK_CONTAINER(view->rail_apps));
                        g_assert_nonnull(buttons);
                        record(report, "first_favorite", rect(buttons->data, window));
                        g_list_free(buttons);
                }
                GdkRectangle second = rect(rows->next->data, window);
                if (p->columns > 1) {
                        g_assert_cmpint(second.x, >, first.x);
                        g_assert_cmpint(second.y, ==, first.y);
                } else {
                        g_assert_cmpint(second.x, ==, first.x);
                        g_assert_cmpint(second.y, >, first.y);
                }
        }
        gint x, y, width, height;
        gtk_window_get_position(GTK_WINDOW(window), &x, &y);
        gtk_window_get_size(GTK_WINDOW(window), &width, &height);
        GdkScreen *screen = gtk_widget_get_screen(window);
        GdkRectangle monitor;
        gdk_screen_get_monitor_geometry(screen, 0, &monitor);
        g_assert_cmpint(x, >=, monitor.x); g_assert_cmpint(y, >=, monitor.y);
        g_assert_cmpint(x + width, <=, monitor.x + monitor.width);
        g_assert_cmpint(y + height, <=, monitor.y + monitor.height);
        if (G_TYPE_CHECK_INSTANCE_TYPE(base, BRISK_TYPE_LAYOUT_WINDOW) && BRISK_LAYOUT_WINDOW(base)->layout->fullscreen) {
                /* Launchpad and GNOME's grid cover the screen beside the panel. */
                gint panel_w = base->position == GTK_POS_LEFT || base->position == GTK_POS_RIGHT ?
                        gtk_widget_get_allocated_width(base->relative_to) : 0;
                gint panel_h = base->position == GTK_POS_TOP || base->position == GTK_POS_BOTTOM ?
                        gtk_widget_get_allocated_height(base->relative_to) : 0;
                g_assert_cmpint(width, ==, monitor.width - panel_w);
                g_assert_cmpint(height, ==, monitor.height - panel_h);
        } else if (G_TYPE_CHECK_INSTANCE_TYPE(base, BRISK_TYPE_LAYOUT_WINDOW) && BRISK_LAYOUT_WINDOW(base)->layout->centered) {
                gint left_panel = base->position == GTK_POS_LEFT ? gtk_widget_get_allocated_width(base->relative_to) : 0;
                g_assert_cmpint(ABS((2*x + width) - (monitor.width + left_panel)), <=, 1);
        }
        gchar *theme = NULL;
        g_object_get(gtk_settings_get_default(), "gtk-theme-name", &theme, NULL);
        g_string_append_printf(report, "\"window\": [%d,%d,%d,%d],\n\"scale\": %d,\n\"gtk_theme\": \"%s\",\n\"layout\": \"%s\",\n\"visible_apps\": %u\n}\n", x,y,width,height,
                gtk_widget_get_scale_factor(window), theme, brisk_menu_window_get_id(base), g_list_length(rows));
        g_free(theme);
        if (output) {
                GError *error = NULL;
                GdkPixbuf *pix = gdk_pixbuf_get_from_window(gtk_widget_get_window(window), 0, 0, width, height);
                g_assert_nonnull(pix);
                g_assert_true(gdk_pixbuf_save(pix, output, "png", &error, NULL));
                g_assert_no_error(error);
                gchar *json = g_strconcat(output, ".json", NULL);
                g_assert_true(g_file_set_contents(json, report->str, -1, &error));
                g_assert_no_error(error);
                g_free(json); g_object_unref(pix);
        }
        g_print("%s", report->str);
        g_string_free(report, TRUE); g_list_free(rows);
}

static void press(GtkWidget *window, guint key, GdkModifierType modifiers)
{
        GdkEvent *event = gdk_event_new(GDK_KEY_PRESS);
        event->key.window = g_object_ref(gtk_widget_get_window(window));
        GdkDisplay *display = gtk_widget_get_display(window);
        GdkDevice *keyboard = gdk_device_manager_get_client_pointer(gdk_display_get_device_manager(display));
        keyboard = gdk_device_get_associated_device(keyboard);
        gdk_event_set_device(event, keyboard);
        event->key.keyval = key; event->key.state = modifiers;
        GdkKeymapKey *keys = NULL;
        gint n_keys = 0;
        if (gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(gtk_widget_get_display(window)), key, &keys, &n_keys)) {
                event->key.hardware_keycode = (guint16)keys[0].keycode;
                event->key.group = (guint8)keys[0].group;
                g_free(keys);
        }
        gboolean handled = FALSE;
        g_signal_emit_by_name(window, "key-press-event", event, &handled);
        gdk_event_free(event); pump(50);
}

int main(int argc, char **argv)
{
        g_assert_cmpint(argc, >=, 2);
        const gchar *layout = argv[1];
        const gchar *output = argc > 2 ? argv[2] : NULL;
        gtk_init(&argc, &argv);
        if (g_getenv("BRISK_RENDER_THEME"))
                g_object_set(gtk_settings_get_default(),
                             "gtk-theme-name", g_getenv("BRISK_RENDER_THEME"),
                             "gtk-application-prefer-dark-theme", g_strcmp0(g_getenv("BRISK_RENDER_DARK"), "1") == 0,
                             NULL);
        brisk_resources_register_resource();
        GSettings *settings = g_settings_new("com.solus-project.brisk-menu");
        gchar *initial = g_settings_get_string(settings, "layout");
        g_assert_cmpstr(initial, ==, "default"); g_free(initial);
        GSettingsSchema *schema = g_settings_schema_source_lookup(g_settings_schema_source_get_default(), "com.solus-project.brisk-menu", TRUE);
        GSettingsSchemaKey *key = g_settings_schema_get_key(schema, "layout");
        GVariant *invalid = g_variant_ref_sink(g_variant_new_string("unknown-layout"));
        g_assert_false(g_settings_schema_key_range_check(key, invalid));
        g_variant_unref(invalid); g_settings_schema_key_unref(key); g_settings_schema_unref(schema);
        g_assert_true(g_settings_set_string(settings, "layout", layout));
        const gchar *pins[] = {"app0.desktop","app1.desktop","app2.desktop","app3.desktop","app4.desktop","app5.desktop","app6.desktop","app7.desktop","app8.desktop","app9.desktop","app10.desktop","app11.desktop",NULL};
        g_settings_set_strv(settings, "favourites", pins);
        g_settings_set_string(settings, "hot-key", "");
        GtkWidget *panel = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gboolean left = g_strcmp0(g_getenv("BRISK_PANEL_POSITION"), "left") == 0;
        gboolean top = g_strcmp0(g_getenv("BRISK_PANEL_POSITION"), "top") == 0;
        gint thickness = g_getenv("BRISK_PANEL_SIZE") ? atoi(g_getenv("BRISK_PANEL_SIZE")) : 30;
        GdkRectangle monitor;
        gdk_screen_get_monitor_geometry(gdk_screen_get_default(), 0, &monitor);
        gtk_window_set_default_size(GTK_WINDOW(panel), left ? thickness : monitor.width, left ? monitor.height : thickness);
        gtk_window_move(GTK_WINDOW(panel), 0, top || left ? 0 : monitor.height - thickness);
        gtk_widget_show(panel); pump(100);
        BriskMenuWindow *base = g_str_equal(layout, "default") ? brisk_classic_window_new(panel) : brisk_layout_window_new(panel);
        GtkWidget *window = GTK_WIDGET(base), *apps, *scroll, *categories;
        if (g_str_equal(layout, "default")) {
                apps = BRISK_CLASSIC_WINDOW(base)->apps;
                scroll = BRISK_CLASSIC_WINDOW(base)->apps_scroll;
                categories = BRISK_CLASSIC_WINDOW(base)->sidebar_scroll;
        } else {
                apps = BRISK_LAYOUT_WINDOW(base)->apps;
                scroll = BRISK_LAYOUT_WINDOW(base)->apps_scroll;
                categories = BRISK_LAYOUT_WINDOW(base)->categories_scroll;
                g_assert_cmpstr(brisk_menu_window_get_id(base), ==, layout);
        }
        brisk_menu_window_load_menus(base);
        brisk_menu_window_pump_settings(base);
        brisk_menu_window_set_parent_position(base, left ? GTK_POS_LEFT : top ? GTK_POS_TOP : GTK_POS_BOTTOM);
        /* The fixture's new launchers make the menu reload its applications two
         * seconds later, which goes back to the first section: not in mid-test. */
        gtk_widget_show(window); pump(2500);
        gtk_widget_show(window);
        brisk_menu_window_update_screen_position(base); pump(150);
        count_rows(apps, 12);
        count_rail(base, 12);
        if (g_str_equal(layout, "macos") || g_str_equal(layout, "ubuntu") || g_str_equal(layout, "android")) {
                g_assert_true(BRISK_LAYOUT_WINDOW(base)->layout->fullscreen);
                g_assert_cmpstr(brisk_section_get_id(base->active_section), ==, "all-items:main");
        }
        geometry(base, apps, scroll, categories, output);

        /* Real filtering and category radios, including Unicode case folding. */
        gtk_entry_set_text(GTK_ENTRY(base->search), "fIrEfOx"); count_rows(apps, 1);
        gtk_entry_set_text(GTK_ENTRY(base->search), "STRASSE"); count_rows(apps, 12);
        gtk_entry_set_text(GTK_ENTRY(base->search), "no-such-app-619"); count_rows(apps, 0);
        gtk_entry_set_text(GTK_ENTRY(base->search), ""); count_rows(apps, 12);
        GHashTableIter iter; gpointer box;
        g_hash_table_iter_init(&iter, base->section_boxes);
        guint radios = 0;
        while (g_hash_table_iter_next(&iter, NULL, &box)) {
                GList *children = gtk_container_get_children(GTK_CONTAINER(box));
                for (GList *p = children; p; p = p->next) {
                        if (GTK_IS_BOX(p->data)) /* a column of categories: look at its buttons too */
                                children = g_list_concat(children, gtk_container_get_children(p->data));
                        if (!GTK_IS_RADIO_BUTTON(p->data)) continue;
                        if (g_str_equal(layout, "win311")) { /* all in view, in two rows */
                                GdkRectangle button = rect(p->data, window), bar = rect(categories, window);
                                g_assert_cmpint(button.y + button.height, <=, bar.y + bar.height);
                                g_assert_cmpint(bar.height, <, 3 * button.height);
                                g_assert_cmpint(bar.height, >=, 2 * button.height);
                        }
                        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(p->data), TRUE);
                        count_rows(apps, 12); radios++;
                }
                g_list_free(children);
        }
        g_assert_cmpuint(radios, >=, 4);
        brisk_menu_window_select_sections(base);
        const gchar *one[] = {"app5.desktop", NULL};
        g_settings_set_strv(settings, "favourites", one); count_rows(apps, 1);
        count_rail(base, 1);
        g_settings_set_strv(settings, "favourites", pins); count_rows(apps, 12);
        count_rail(base, 12);
        /* Favorites change places: a drag forwards, backwards, and nowhere. */
        g_assert_true(brisk_favourites_move(settings, "app0.desktop", "app2.desktop"));
        check_order(base, apps, settings, "app1.desktop app2.desktop app0.desktop app3.desktop");
        g_assert_true(brisk_favourites_move(settings, "app3.desktop", "app1.desktop"));
        check_order(base, apps, settings, "app3.desktop app1.desktop app2.desktop app0.desktop");
        g_assert_false(brisk_favourites_move(settings, "app3.desktop", "app3.desktop"));
        g_assert_false(brisk_favourites_move(settings, "gone.desktop", "app3.desktop"));
        g_settings_set_strv(settings, "favourites", pins); count_rows(apps, 12);

        if (!g_str_equal(layout, "default")) {
                /* A new account has no favourites: the menu opens on every app,
                 * never on an empty Pinned list (1.27 live system). */
                const gchar *none[] = {"", NULL};  /* the schema default */
                g_settings_set_strv(settings, "favourites", none);
                gtk_widget_hide(window); pump(50);
                g_assert_cmpstr(brisk_section_get_id(base->active_section), ==, "all-items:main");
                count_rows(apps, 12);
                g_settings_set_strv(settings, "favourites", pins);
                gtk_widget_show(window); pump(50);
        }

        if (!g_str_equal(layout, "default")) {
                gtk_widget_grab_focus(base->search); press(window, GDK_KEY_Tab, 0);
                g_assert_nonnull(gtk_window_get_focus(GTK_WINDOW(window)));
                g_assert_true(gtk_window_get_focus(GTK_WINDOW(window)) != base->search);
                gtk_widget_grab_focus(base->search); press(window, GDK_KEY_Down, 0);
                GtkWidget *first = gtk_window_get_focus(GTK_WINDOW(window));
                g_assert_true(GTK_IS_FLOW_BOX_CHILD(first));
                press(window, BRISK_LAYOUT_WINDOW(base)->layout->columns > 1 ? GDK_KEY_Right : GDK_KEY_Down, 0);
                g_assert_true(GTK_IS_FLOW_BOX_CHILD(gtk_window_get_focus(GTK_WINDOW(window))));
                g_assert_true(gtk_window_get_focus(GTK_WINDOW(window)) != first);
                press(window, GDK_KEY_Return, 0); pump(150);
                g_assert_true(g_file_test(g_getenv("BRISK_LAUNCH_MARKER"), G_FILE_TEST_EXISTS));
                g_unlink(g_getenv("BRISK_LAUNCH_MARKER"));
                gtk_widget_show(window); pump(50);
        }

        if (g_str_equal(layout, "mint")) {
                GList *buttons = gtk_container_get_children(GTK_CONTAINER(BRISK_LAYOUT_WINDOW(base)->rail_apps));
                gtk_widget_grab_focus(buttons->data);
                press(window, GDK_KEY_space, 0); pump(150);
                g_assert_true(g_file_test(g_getenv("BRISK_LAUNCH_MARKER"), G_FILE_TEST_EXISTS));
                g_unlink(g_getenv("BRISK_LAUNCH_MARKER"));
                g_list_free(buttons);
                gtk_widget_show(window); pump(50);
        }

        /* Keyboard Down reaches a result; Menu opens the shared app actions. */
        gtk_entry_set_text(GTK_ENTRY(base->search), "Firefox"); count_rows(apps, 1);
        GList *rows = visible_rows(apps);
        GtkWidget *button = gtk_bin_get_child(GTK_BIN(rows->data));
        if (!g_str_equal(layout, "default")) {
                gtk_widget_grab_focus(base->search); press(window, GDK_KEY_Down, 0);
                g_assert_true(GTK_IS_FLOW_BOX_CHILD(gtk_window_get_focus(GTK_WINDOW(window))));
                press(window, GDK_KEY_Menu, 0);
        } else {
                BriskItem *item = NULL; g_object_get(button, "item", &item, NULL);
                g_signal_emit_by_name(button, "show-context-menu", item);
        }
        g_assert_nonnull(base->context_menu); g_assert_nonnull(base->context_group);
        gchar **actions = g_action_group_list_actions(base->context_group);
        gboolean action_found = FALSE, pin_found = FALSE;
        for (guint i = 0; actions[i]; i++) {
                if (g_str_equal(actions[i], "apps.action-0")) {
                        g_action_group_activate_action(base->context_group, actions[i], NULL);
                        action_found = TRUE;
                }
                if (strstr(actions[i], "unpin")) pin_found = TRUE;
        }
        g_strfreev(actions);
        g_assert_true(action_found); g_assert_true(pin_found);
        pump(150); g_assert_true(g_file_test(g_getenv("BRISK_ACTION_MARKER"), G_FILE_TEST_EXISTS));
        gtk_menu_popdown(GTK_MENU(base->context_menu));
        brisk_menu_window_select_sections(base);
        g_action_group_activate_action(base->context_group, "favourites.unpin", NULL);
        gtk_entry_set_text(GTK_ENTRY(base->search), ""); count_rows(apps, 11);
        count_rail(base, 11);
        g_settings_set_strv(settings, "favourites", pins); count_rows(apps, 12);
        count_rail(base, 12);
        gtk_widget_show(window); pump(50);
        gtk_entry_set_text(GTK_ENTRY(base->search), "Firefox"); count_rows(apps, 1);
        /* Search Enter launches the one matching fixture, including when the
         * category currently points elsewhere. It never launches a real app. */
        g_signal_emit_by_name(base->search, "activate"); pump(150);
        g_assert_true(g_file_test(g_getenv("BRISK_LAUNCH_MARKER"), G_FILE_TEST_EXISTS));
        g_list_free(rows);
        gtk_widget_hide(window); pump(50);
        g_assert_cmpstr(gtk_entry_get_text(GTK_ENTRY(base->search)), ==, "");
        gtk_widget_show(window); pump(50); count_rows(apps, 12);
        GdkEvent *escape = gdk_event_new(GDK_KEY_RELEASE);
        escape->key.keyval = GDK_KEY_Escape;
        gboolean handled = FALSE;
        g_signal_emit_by_name(window, "key-release-event", escape, &handled);
        gdk_event_free(escape); g_assert_false(gtk_widget_get_visible(window));
        gtk_widget_destroy(window); gtk_widget_destroy(panel); g_object_unref(settings);
        pump(50);
        return 0;
}
