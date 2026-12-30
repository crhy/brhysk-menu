/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "util.h"

BRISK_BEGIN_PEDANTIC
#include "apps/apps-backend.h"
#include "apps/apps-item.h"
#include "menu-private.h"
BRISK_END_PEDANTIC

static GPtrArray *items, *sections;

static void collect(__brisk_unused__ BriskBackend *backend, gpointer object, GPtrArray *array)
{
        g_ptr_array_add(array, object);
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
        g_ptr_array_unref(items);
        g_ptr_array_unref(sections);
        g_object_unref(backend);
        return 0;
}
