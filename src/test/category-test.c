/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "util.h"

BRISK_BEGIN_PEDANTIC
#include "apps/apps-backend.h"
#include "apps/apps-item.h"
#include "favourites/favourites-section.h"
#include "menu-private.h"
BRISK_END_PEDANTIC

static GPtrArray *items, *sections;

static void collect(__brisk_unused__ BriskBackend *backend, gpointer object, GPtrArray *array)
{
        g_ptr_array_add(array, object);
}

static void check_view(BriskMenuWindow *window, GtkWidget **buttons, BriskSection *section,
                       gchar *term, guint expected)
{
        guint count = 0;
        window->active_section = section;
        window->search_term = term;
        for (guint i = 0; i < items->len; i++) {
                if (brisk_menu_window_filter_apps(window, buttons[i])) {
                        count++;
                        if (section && !term) {
                                g_assert_true(brisk_section_can_show_item(section,
                                                                         g_ptr_array_index(items, i)));
                        }
                }
        }
        g_print("%s / %s: %u\n", section ? brisk_section_get_id(section) : "All",
                term ? term : "browse", count);
        g_assert_cmpuint(count, ==, expected);
}

static void count_refresh(__brisk_unused__ BriskBackend *backend, guint *count)
{
        (*count)++;
}

static void check_independent_menus(BriskFavouritesBackend *first, BriskItem *example,
                                    BriskItem *pro)
{
        BriskFavouritesBackend *second = BRISK_FAVOURITES_BACKEND(brisk_favourites_backend_new());
        const gchar *empty[] = { NULL };
        const gchar *external[] = { "pro.desktop", NULL };
        guint refreshes = 0;
        gulong handler;

        g_settings_set_strv(first->settings, "favourites", empty);
        handler = g_signal_connect(first, "invalidate-filter", G_CALLBACK(count_refresh), &refreshes);
        /* The backend owns a reference to its active item. */
        g_set_object(&first->active_item, example);
        g_set_object(&second->active_item, pro);
        g_action_activate(G_ACTION(first->action_add), NULL);
        g_assert_true(brisk_favourites_backend_is_pinned(first, example));
        g_assert_true(brisk_favourites_backend_is_pinned(second, example));
        g_assert_false(brisk_favourites_backend_is_pinned(second, pro));
        g_assert_true(second->active_item == pro);
        g_assert_cmpuint(refreshes, ==, 1);

        g_set_object(&first->active_item, example);
        g_action_activate(G_ACTION(first->action_remove), NULL);
        g_assert_false(brisk_favourites_backend_is_pinned(first, example));
        g_assert_false(brisk_favourites_backend_is_pinned(second, example));
        g_assert_cmpuint(refreshes, ==, 2);

        /* A settings change from another menu must refresh the first one. */
        g_settings_set_strv(second->settings, "favourites", external);
        g_assert_cmpuint(refreshes, ==, 3);
        g_assert_true(brisk_favourites_backend_is_pinned(first, pro));
        g_signal_handler_disconnect(first, handler);
        g_object_unref(second);
}

static void check_filters(void)
{
        BriskMenuWindow window = { 0 };
        GtkWidget *buttons[2];
        BriskBackend *backend = brisk_favourites_backend_new();
        BriskFavouritesBackend *favs = BRISK_FAVOURITES_BACKEND(backend);
        BriskSection *pinned = brisk_favourites_section_new(favs);
        const gchar *ids[] = { "pro.desktop", "example.desktop", NULL };
        BriskItem *example = g_ptr_array_index(items, 0);
        GDesktopAppInfo *info = g_desktop_app_info_new("pro.desktop");
        BriskItem *pro = NULL;

        g_assert_nonnull(info);
        pro = brisk_apps_item_new(info, "Other.mate-directory");
        g_object_unref(info);

        check_independent_menus(favs, example, pro);
        g_settings_set_strv(favs->settings, "favourites", ids);
        /* Pin order overrides alphabetical order, even for adjacent entries. */
        window.active_section = pinned;
        g_assert_cmpint(brisk_menu_window_sort(&window, pro, example), <, 0);
        g_assert_cmpint(brisk_menu_window_sort(&window, example, pro), >, 0);
        g_assert_cmpint(brisk_menu_window_sort(&window, pro, pro), ==, 0);
        /* Searching overrides pin order. Example must beat ExamplePro. */
        window.search_term = "example";
        g_assert_cmpint(brisk_menu_window_sort(&window, example, pro), <, 0);
        g_assert_cmpint(brisk_menu_window_sort(&window, pro, example), >, 0);
        g_assert_cmpint(brisk_menu_window_sort(&window, example, example), ==, 0);
        /* Equal prefix matches fall back to display-name order. */
        window.search_term = "exa";
        g_assert_cmpint(brisk_menu_window_sort(&window, example, pro), <, 0);
        g_object_unref(pro);

        window.item_store = g_hash_table_new(g_str_hash, g_str_equal);
        for (guint i = 0; i < items->len; i++) {
                BriskItem *item = g_ptr_array_index(items, i);
                buttons[i] = g_object_ref_sink(g_object_new(BRISK_TYPE_MENU_ENTRY_BUTTON,
                                                             "item", g_object_ref(item), NULL));
                g_hash_table_insert(window.item_store, (gpointer)brisk_item_get_id(item), buttons[i]);
        }
        check_view(&window, buttons, NULL, NULL, 1);
        check_view(&window, buttons, pinned, NULL, 1);
        for (guint i = 0; i < sections->len; i++) {
                BriskSection *section = g_ptr_array_index(sections, i);
                check_view(&window, buttons, section, "example", 1);
                check_view(&window, buttons, section, "image editor", 1);
                check_view(&window, buttons, section, "fét", 1);
                check_view(&window, buttons, section, "rasse", 1);
                check_view(&window, buttons, section, "unmatched", 0);
                check_view(&window, buttons, section, NULL, 1);
        }
        g_hash_table_unref(window.item_store);
        for (guint i = 0; i < items->len; i++) {
                g_object_unref(buttons[i]);
        }
        g_object_unref(pinned);
        g_object_unref(backend);
}

int main(int argc, char **argv)
{
        BriskBackend *backend = NULL;
        gtk_init(&argc, &argv);
        items = g_ptr_array_new_with_free_func(g_object_unref);
        sections = g_ptr_array_new_with_free_func(g_object_unref);
        backend = brisk_apps_backend_new();
        g_signal_connect(backend, "item-added", G_CALLBACK(collect), items);
        g_signal_connect(backend, "section-added", G_CALLBACK(collect), sections);
        brisk_backend_load(backend);
        while (sections->len == 0) {
                g_main_context_iteration(NULL, TRUE);
        }
        g_assert_cmpuint(sections->len, ==, 2);
        g_assert_cmpuint(items->len, ==, 2);
        for (guint i = 0; i < sections->len; i++) {
                BriskSection *section = g_ptr_array_index(sections, i);
                guint count = 0;
                for (guint j = 0; j < items->len; j++) {
                        if (brisk_section_can_show_item(section, g_ptr_array_index(items, j))) {
                                count++;
                        }
                }
                g_assert_cmpuint(count, ==, 1);
        }
        check_filters();
        g_ptr_array_unref(items);
        g_ptr_array_unref(sections);
        g_object_unref(backend);
        return 0;
}
