/* SPDX-License-Identifier: GPL-2.0-or-later
 * Theme layouts share Brisk's backends, entry widgets, filtering and launcher.
 * The classic and dash views remain the unchanged legacy/default path.
 */
#include "layout-window.h"
#include "classic/category-button.h"
#include "classic/classic-entry-button.h"
#include "dash/dash-entry-button.h"
#include "lib/styles.h"
#include <glib/gi18n.h>

G_DEFINE_TYPE(BriskLayoutWindow, brisk_layout_window, BRISK_TYPE_MENU_WINDOW)

static const BriskLayout layouts[] = {
        /* id       width height columns categories  bottom center places rail  raised fullscr start heading */
        {"win311",   640, 460, 4, GTK_POS_TOP,    TRUE,  FALSE, FALSE, FALSE, TRUE,  FALSE, FALSE, NULL},
        {"winxp",    420, 520, 1, GTK_POS_RIGHT,  TRUE,  FALSE, TRUE,  FALSE, FALSE, FALSE, TRUE,  NULL},
        {"win7",     420, 540, 1, GTK_POS_RIGHT,  TRUE,  FALSE, TRUE,  FALSE, FALSE, FALSE, TRUE,  NULL},
        {"win11",    640, 680, 6, GTK_POS_TOP,    FALSE, TRUE,  FALSE, FALSE, FALSE, FALSE, FALSE, N_("Pinned")},
        {"macos",   1920,1080, 7, GTK_POS_BOTTOM, FALSE, TRUE,  FALSE, FALSE, FALSE, TRUE,  FALSE, NULL},
        {"ubuntu",  1920,1080, 8, GTK_POS_LEFT,   FALSE, TRUE,  FALSE, FALSE, FALSE, TRUE,  FALSE, NULL},
        {"mint",     620, 540, 1, GTK_POS_LEFT,   FALSE, FALSE, FALSE, TRUE,  FALSE, FALSE, FALSE, NULL},
        {"android", 1920,1080, 6, GTK_POS_TOP,    FALSE, TRUE,  FALSE, FALSE, FALSE, TRUE,  FALSE, NULL},
        {"geoworks", 460, 520, 1, GTK_POS_LEFT,   TRUE,  FALSE, FALSE, FALSE, TRUE,  FALSE, FALSE, NULL},
};

const BriskLayout *brisk_layout_lookup(const gchar *id)
{
        for (guint i = 0; i < G_N_ELEMENTS(layouts); i++)
                if (g_strcmp0(id, layouts[i].id) == 0) return &layouts[i];
        return NULL;
}

static void brisk_layout_window_add_item(BriskMenuWindow *self, BriskItem *item,
                                       __brisk_unused__ BriskBackend *backend);
static void brisk_layout_window_add_section(BriskMenuWindow *self, BriskSection *section,
                                          __brisk_unused__ BriskBackend *backend);
static void brisk_layout_window_invalidate_filter(BriskMenuWindow *self,
                                                __brisk_unused__ BriskBackend *backend);
static void brisk_layout_window_reset(BriskMenuWindow *self, BriskBackend *backend);
static void brisk_layout_window_hide(GtkWidget *widget);
static void brisk_layout_window_associate_category(BriskMenuWindow *self, GtkWidget *button);
static void brisk_layout_window_on_toggled(BriskMenuWindow *self, GtkWidget *button);
static gboolean brisk_layout_window_on_enter(BriskMenuWindow *self, __brisk_unused__ GdkEvent *event,
                                           GtkWidget *button);
static void brisk_layout_window_key_activate(BriskLayoutWindow *self, __brisk_unused__ gpointer v);
static void brisk_layout_window_activated(__brisk_unused__ BriskMenuWindow *self,
                                        GtkFlowBoxChild *row, __brisk_unused__ gpointer v);
static void brisk_layout_window_set_filters_enabled(BriskLayoutWindow *self, gboolean enabled);
static gboolean brisk_layout_window_filter_apps(GtkFlowBoxChild *row, gpointer v);
static gint brisk_layout_window_sort(GtkFlowBoxChild *row1, GtkFlowBoxChild *row2, gpointer v);
static void refresh_rail(BriskMenuWindow *base);
static void sync_all_button(BriskLayoutWindow *self);

/* The name shown with the user's picture: the full name, or the login name
 * on an account without one (GLib then says "Unknown", as on a live system). */
static const gchar *display_name(void)
{
        const gchar *name = g_get_real_name();
        return name && *name && g_strcmp0(name, "Unknown") != 0 ? name : g_get_user_name();
}

static void select_initial_section(BriskMenuWindow *base)
{
        const gchar *id = BRISK_LAYOUT_WINDOW(base)->layout->id;
        /* A new account has no favourites yet: open on every app rather than
         * an empty Pinned list (seen on the 1.27 live system). */
        gchar **pins = g_settings_get_strv(base->settings, "favourites");
        gboolean no_pins = TRUE;  /* MATE's default is [''], an empty entry */
        for (guint i = 0; pins && pins[i]; i++)
                if (*pins[i]) no_pins = FALSE;
        g_strfreev(pins);
        if (no_pins || g_str_equal(id, "macos") || g_str_equal(id, "ubuntu") || g_str_equal(id, "android")) {
                GtkWidget *all = g_hash_table_lookup(base->item_store, "all-items:main");
                if (GTK_IS_TOGGLE_BUTTON(all)) {
                        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(all), TRUE);
                        return;
                }
        }
        brisk_menu_window_select_sections(base);
}

static void destroy_rail_button(GtkWidget *button, __brisk_unused__ gpointer data)
{
        gtk_widget_destroy(button);
}

static gboolean refresh_rail_idle(gpointer data)
{
        BriskLayoutWindow *self = data;
        self->rail_refresh_id = 0;
        refresh_rail(BRISK_MENU_WINDOW(self));
        return G_SOURCE_REMOVE;
}

static void brisk_layout_window_destroy(GtkWidget *widget)
{
        BriskLayoutWindow *self = BRISK_LAYOUT_WINDOW(widget);
        if (self->rail_refresh_id) {
                g_source_remove(self->rail_refresh_id);
                self->rail_refresh_id = 0;
        }
        GTK_WIDGET_CLASS(brisk_layout_window_parent_class)->destroy(widget);
}

static void brisk_layout_window_add_item(BriskMenuWindow *self, BriskItem *item,
                                       __brisk_unused__ BriskBackend *backend)
{
        BriskMenuEntryButton *button = NULL;
        const gchar *item_id = brisk_item_get_id(item);

        BriskLayoutWindow *view = BRISK_LAYOUT_WINDOW(self);
        if (view->layout->columns == 1) {
                button = BRISK_MENU_ENTRY_BUTTON(brisk_classic_entry_button_new(self->launcher, item));
                gtk_label_set_width_chars(GTK_LABEL(BRISK_CLASSIC_ENTRY_BUTTON(button)->label), 18);
        } else {
                button = brisk_dash_entry_button_new(self->launcher, item);
                gtk_label_set_max_width_chars(GTK_LABEL(BRISK_DASH_ENTRY_BUTTON(button)->label), 12);
                /* Launchpad and Ubuntu's app grid show large icons. */
                const gchar *id = view->layout->id;
                gint size = view->layout->fullscreen ? view->icon_size : g_str_equal(id, "win11") ? 32 : 48;
                gtk_image_set_pixel_size(GTK_IMAGE(BRISK_DASH_ENTRY_BUTTON(button)->image), size);
        }
        /* Geoworks draws framed buttons; Program Manager groups show bare icons. */
        if (view->layout->raised && !g_str_equal(view->layout->id, "win311")) {
                gtk_style_context_remove_class(gtk_widget_get_style_context(GTK_WIDGET(button)), "flat");
                gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NORMAL);
        }
        g_signal_connect_swapped(button,
                                 "show-context-menu",
                                 G_CALLBACK(brisk_menu_window_show_context),
                                 self);
        gtk_container_add(GTK_CONTAINER(BRISK_LAYOUT_WINDOW(self)->apps), GTK_WIDGET(button));
        gtk_widget_show_all(GTK_WIDGET(button));

        g_hash_table_insert(self->item_store, g_strdup(item_id), GTK_WIDGET(button));
        if (view->rail_apps && !view->rail_refresh_id)
                view->rail_refresh_id = g_idle_add(refresh_rail_idle, view);
}

static void brisk_layout_window_show(GtkWidget *widget)
{
        /* Sources finish loading after the Favorites backend's initial signal.
         * Rebuild on opening as well, including after an application reload. */
        refresh_rail(BRISK_MENU_WINDOW(widget));
        GTK_WIDGET_CLASS(brisk_layout_window_parent_class)->show(widget);
}

/* Windows 3.11 shows all categories at once, in two rows: columns of two. */
static GtkWidget *category_column(GtkWidget *box)
{
        autofree(GList) *columns = gtk_container_get_children(GTK_CONTAINER(box));
        GList *last = g_list_last(columns);
        if (last) {
                autofree(GList) *buttons = gtk_container_get_children(GTK_CONTAINER(last->data));
                if (g_list_length(buttons) < 2) return last->data;
        }
        GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_box_pack_start(GTK_BOX(box), column, FALSE, FALSE, 0);
        gtk_widget_show(column);
        return column;
}

static void brisk_layout_window_add_section(BriskMenuWindow *self, BriskSection *section,
                                          __brisk_unused__ BriskBackend *backend)
{
        GtkWidget *button = NULL;
        const gchar *section_id = brisk_section_get_id(section);
        GtkWidget *box_target = NULL;

        /* Skip dupes. Sections are uniquely namespaced */
        if (g_hash_table_lookup(self->item_store, section_id) != NULL) {
                return;
        }

        box_target = brisk_menu_window_get_section_box(self, backend);
        const BriskLayout *layout = BRISK_LAYOUT_WINDOW(self)->layout;
        gtk_orientable_set_orientation(GTK_ORIENTABLE(box_target),
                (layout->categories == GTK_POS_TOP || layout->categories == GTK_POS_BOTTOM)
                ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL);

        const gboolean two_rows = layout->raised && layout->categories == GTK_POS_TOP;
        GtkWidget *first = BRISK_LAYOUT_WINDOW(self)->first_column;
        /* Favorites and All are backends of their own: they share the first column. */
        if (two_rows && !g_str_equal(brisk_backend_get_id(backend), "apps") &&
            gtk_widget_get_parent(box_target) != first) {
                g_object_ref(box_target);
                gtk_container_remove(GTK_CONTAINER(gtk_widget_get_parent(box_target)), box_target);
                gtk_box_pack_start(GTK_BOX(first), box_target, FALSE, FALSE, 0);
                g_object_unref(box_target);
        }

        button = brisk_classic_category_button_new(section);
        gtk_radio_button_join_group(GTK_RADIO_BUTTON(button),
                                    GTK_RADIO_BUTTON(self->section_box_leader));
        gtk_box_pack_start(GTK_BOX(two_rows ? category_column(box_target) : box_target),
                           button, FALSE, FALSE, 0);
        brisk_layout_window_associate_category(self, button);
        gtk_widget_show_all(button);

        /* Avoid new dupes */
        g_hash_table_insert(self->item_store, g_strdup(section_id), button);

        select_initial_section(self);
}

/* Keep the Mint launch rail in the user's pinned order. Entry buttons retain
 * their normal launch, drag and context actions, independently of search. */
static void refresh_rail(BriskMenuWindow *base)
{
        BriskLayoutWindow *self = BRISK_LAYOUT_WINDOW(base);
        if (!self->rail_apps) return;
        gtk_container_foreach(GTK_CONTAINER(self->rail_apps), destroy_rail_button, NULL);
        gchar **pins = g_settings_get_strv(base->settings, "favourites");
        for (guint i = 0; pins[i]; i++) {
                GtkWidget *source = g_hash_table_lookup(base->item_store, pins[i]);
                if (!BRISK_IS_MENU_ENTRY_BUTTON(source)) continue;
                BriskItem *item = NULL;
                g_object_get(source, "item", &item, NULL);
                GtkWidget *button = brisk_classic_entry_button_new(base->launcher, g_object_ref(item));
                GtkWidget *label = BRISK_CLASSIC_ENTRY_BUTTON(button)->label;
                gtk_widget_set_tooltip_text(button, gtk_label_get_text(GTK_LABEL(label)));
                atk_object_set_name(gtk_widget_get_accessible(button), gtk_label_get_text(GTK_LABEL(label)));
                gtk_widget_set_no_show_all(label, TRUE);
                gtk_widget_hide(label);
                gtk_widget_set_can_focus(button, TRUE);
                gtk_image_set_pixel_size(GTK_IMAGE(BRISK_CLASSIC_ENTRY_BUTTON(button)->image), 32);
                gtk_widget_set_margin_end(BRISK_CLASSIC_ENTRY_BUTTON(button)->image, 0);
                g_signal_connect_swapped(button, "show-context-menu", G_CALLBACK(brisk_menu_window_show_context), base);
                gtk_box_pack_start(GTK_BOX(self->rail_apps), button, FALSE, FALSE, 0);
        }
        g_strfreev(pins);
        gtk_widget_show_all(self->rail_apps);
}

static void brisk_layout_window_invalidate_filter(BriskMenuWindow *self,
                                                BriskBackend *backend)
{
        if (backend) refresh_rail(self);
        gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(BRISK_LAYOUT_WINDOW(self)->apps));
        gtk_flow_box_invalidate_sort(GTK_FLOW_BOX(BRISK_LAYOUT_WINDOW(self)->apps));

        gtk_flow_box_unselect_all(GTK_FLOW_BOX(BRISK_LAYOUT_WINDOW(self)->apps));
}

static void brisk_layout_window_reset(BriskMenuWindow *self, BriskBackend *backend)
{
        GtkWidget *box_target = NULL;
        GList *kids = NULL, *elem = NULL;
        const gchar *backend_id = NULL;

        backend_id = brisk_backend_get_id(backend);

        box_target = brisk_menu_window_get_section_box(self, backend);
        gtk_container_foreach(GTK_CONTAINER(box_target),
                              (GtkCallback)brisk_menu_window_remove_category,
                              self);

        /* Manual work for the items */
        kids = gtk_container_get_children(GTK_CONTAINER(BRISK_LAYOUT_WINDOW(self)->apps));
        for (elem = kids; elem; elem = elem->next) {
                GtkWidget *row = elem->data;
                GtkWidget *child = NULL;
                BriskItem *item = NULL;
                const gchar *local_backend_id = NULL;
                const gchar *local_id = NULL;

                if (!GTK_IS_BIN(GTK_BIN(row))) {
                        continue;
                }

                child = gtk_bin_get_child(GTK_BIN(row));
                if (!BRISK_IS_MENU_ENTRY_BUTTON(child)) {
                        continue;
                }

                g_object_get(child, "item", &item, NULL);
                if (!item) {
                        g_warning("missing item for entry in backend '%s'", backend_id);
                        continue;
                }

                local_backend_id = brisk_item_get_backend_id(item);
                if (!g_str_equal(backend_id, local_backend_id)) {
                        continue;
                }
                local_id = brisk_item_get_id(item);
                if (g_hash_table_lookup(self->item_store, local_id) == child)
                        g_hash_table_remove(self->item_store, local_id);
                gtk_widget_destroy(row);
        }
        g_list_free(kids);
        refresh_rail(self);
}

static void brisk_layout_window_hide(GtkWidget *widget)
{
        BriskLayoutWindow *self = NULL;
        GtkAdjustment *adjustment = NULL;
        autofree(GList) *selected_children = NULL;
        GtkWidget *selected = NULL;

        /* Have parent deal with it first */
        GTK_WIDGET_CLASS(brisk_layout_window_parent_class)->hide(widget);

        self = BRISK_LAYOUT_WINDOW(widget);

        /* Remove search filter */
        gtk_entry_set_text(GTK_ENTRY(BRISK_MENU_WINDOW(self)->search), "");

        select_initial_section(BRISK_MENU_WINDOW(self));

        /* Reset scrollbars */
        adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self->apps_scroll));
        gtk_adjustment_set_value(adjustment, 0);
        adjustment =
            gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(self->categories_scroll));
        gtk_adjustment_set_value(adjustment, 0);

        adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self->categories_scroll));
        gtk_adjustment_set_value(adjustment, 0);

        /* Unselect any current "apps" */
        selected_children = gtk_flow_box_get_selected_children(GTK_FLOW_BOX(self->apps));
        selected = g_list_nth_data(selected_children, 0);
        if (selected) {
                gtk_flow_box_unselect_child(GTK_FLOW_BOX(self->apps), GTK_FLOW_BOX_CHILD(selected));
        }
}

static void brisk_layout_window_associate_category(BriskMenuWindow *self, GtkWidget *button)
{
        g_signal_connect_swapped(button, "toggled", G_CALLBACK(brisk_layout_window_on_toggled), self);
        g_signal_connect_swapped(button,
                                 "enter-notify-event",
                                 G_CALLBACK(brisk_layout_window_on_enter),
                                 self);
        g_signal_connect_swapped(button,
                                 "focus-in-event",
                                 G_CALLBACK(brisk_layout_window_on_enter),
                                 self);
}

static void brisk_layout_window_on_toggled(BriskMenuWindow *self, GtkWidget *button)
{
        BriskClassicCategoryButton *cat = NULL;

        /* Skip a double signal due to using a group */
        if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button))) {
                return;
        }

        cat = BRISK_CLASSIC_CATEGORY_BUTTON(button);
        g_object_get(cat, "section", &self->active_section, NULL);
        sync_all_button(BRISK_LAYOUT_WINDOW(self));

        /* Start the filter. */
        brisk_layout_window_invalidate_filter(self, NULL);
}

static gboolean brisk_layout_window_on_enter(BriskMenuWindow *self, __brisk_unused__ GdkEvent *event,
                                           GtkWidget *button)
{
        GtkToggleButton *but = GTK_TOGGLE_BUTTON(button);

        /* Whether we're in rollover mode */
        if (!self->rollover) {
                return GDK_EVENT_PROPAGATE;
        }

        if (gtk_toggle_button_get_active(but) || !gtk_widget_get_visible(button)) {
                return GDK_EVENT_PROPAGATE;
        }

        /* Force activation */
        gtk_widget_grab_focus(button);
        gtk_toggle_button_set_active(but, TRUE);

        return GDK_EVENT_PROPAGATE;
}

static void brisk_layout_window_key_activate(BriskLayoutWindow *self, __brisk_unused__ gpointer v)
{
        autofree(GList) *kids = NULL;
        GList *elem = NULL;
        BriskMenuEntryButton *button = NULL;

        kids = gtk_container_get_children(GTK_CONTAINER(self->apps));

        for (elem = kids; elem; elem = elem->next) {
                GtkWidget *widget = elem->data;

                if (!gtk_widget_get_visible(widget) || !gtk_widget_get_child_visible(widget)) {
                        continue;
                }

                button = BRISK_MENU_ENTRY_BUTTON(gtk_bin_get_child(GTK_BIN(widget)));
                break;
        }
        if (!button) {
                return;
        }
        brisk_menu_entry_button_launch(button);
}

static void brisk_layout_window_activated(__brisk_unused__ BriskMenuWindow *self,
                                        GtkFlowBoxChild *row, __brisk_unused__ gpointer v)
{
        BriskMenuEntryButton *button = NULL;
        GtkWidget *child = NULL;

        child = gtk_bin_get_child(GTK_BIN(row));
        if (!child) {
                return;
        }
        if (!BRISK_IS_MENU_ENTRY_BUTTON(child)) {
                return;
        }
        button = BRISK_MENU_ENTRY_BUTTON(child);
        brisk_menu_entry_button_launch(button);
}

static void brisk_layout_window_set_filters_enabled(BriskLayoutWindow *self, gboolean enabled)
{
        BRISK_MENU_WINDOW(self)->filtering = enabled;
        if (enabled) {
                gtk_flow_box_set_filter_func(GTK_FLOW_BOX(self->apps),
                                             brisk_layout_window_filter_apps,
                                             self,
                                             NULL);
                gtk_flow_box_set_sort_func(GTK_FLOW_BOX(self->apps),
                                           brisk_layout_window_sort,
                                           self,
                                           NULL);
                return;
        }
        gtk_flow_box_set_filter_func(GTK_FLOW_BOX(self->apps), NULL, NULL, NULL);
        gtk_flow_box_set_sort_func(GTK_FLOW_BOX(self->apps), NULL, NULL, NULL);
}

__brisk_pure__ static gboolean brisk_layout_window_filter_apps(GtkFlowBoxChild *row, gpointer v)
{
        BriskMenuWindow *self = NULL;
        GtkWidget *child = NULL;

        self = BRISK_MENU_WINDOW(v);

        if (!self->filtering) {
                return FALSE;
        }

        /* Grab our Entry widget */
        child = gtk_bin_get_child(GTK_BIN(row));

        return brisk_menu_window_filter_apps(self, child);
}

static gint brisk_layout_window_sort(GtkFlowBoxChild *row1, GtkFlowBoxChild *row2, gpointer v)
{
        GtkWidget *child1, *child2 = NULL;
        BriskItem *itemA, *itemB = NULL;
        BriskMenuWindow *self = NULL;

        self = BRISK_MENU_WINDOW(v);

        child1 = gtk_bin_get_child(GTK_BIN(row1));
        child2 = gtk_bin_get_child(GTK_BIN(row2));

        g_object_get(child1, "item", &itemA, NULL);
        g_object_get(child2, "item", &itemB, NULL);

        return brisk_menu_window_sort(self, itemA, itemB);
}

static const gchar *brisk_layout_window_get_id(BriskMenuWindow *base)
{
        return BRISK_LAYOUT_WINDOW(base)->layout->id;
}

/* Position in logical pixels, including on a scaled display or a monitor whose
 * origin is not zero. Size is bounded before placement on every opening. */
static void resize_icon(GtkWidget *row, gpointer data)
{
        BriskLayoutWindow *self = data;
        GtkWidget *button = GTK_IS_BIN(row) ? gtk_bin_get_child(GTK_BIN(row)) : NULL;
        if (BRISK_IS_DASH_ENTRY_BUTTON(button))
                gtk_image_set_pixel_size(GTK_IMAGE(BRISK_DASH_ENTRY_BUTTON(button)->image), self->icon_size);
}

static void brisk_layout_window_position(BriskMenuWindow *base)
{
        BriskLayoutWindow *self = BRISK_LAYOUT_WINDOW(base);
        GdkScreen *screen = gtk_widget_get_screen(GTK_WIDGET(base));
        GdkRectangle area;
        gint x = 0, y = 0, pw = 0, ph = 0;
        if (base->relative_to) {
                gtk_widget_realize(base->relative_to);
                gdk_window_get_origin(gtk_widget_get_window(base->relative_to), &x, &y);
                pw = gtk_widget_get_allocated_width(base->relative_to);
                ph = gtk_widget_get_allocated_height(base->relative_to);
        }
        gint monitor = gdk_screen_get_monitor_at_point(screen, x, y);
        gdk_screen_get_monitor_geometry(screen, monitor, &area);
        if (base->position == GTK_POS_TOP) { area.y += ph; area.height -= ph; }
        if (base->position == GTK_POS_BOTTOM) area.height -= ph;
        if (base->position == GTK_POS_LEFT) { area.x += pw; area.width -= pw; }
        if (base->position == GTK_POS_RIGHT) area.width -= pw;
        if (self->layout->fullscreen) {
                /* Launchpad and GNOME's app grid cover the whole work area. */
                gtk_window_resize(GTK_WINDOW(self), MAX(1, area.width), MAX(1, area.height));
                /* Margins and icons scale with the screen, as Launchpad's and
                 * GNOME's do: 72 px icons at 1080 logical pixels, smaller on a
                 * 768-line laptop, never wider than the screen. */
                gtk_widget_set_margin_start(self->apps, area.width / 10);
                gtk_widget_set_margin_end(self->apps, area.width / 10);
                gint size = CLAMP(area.height / 15, 40, 96);
                if (size != self->icon_size) {
                        self->icon_size = size;
                        gtk_container_foreach(GTK_CONTAINER(self->apps), resize_icon, self);
                }
                gtk_window_move(GTK_WINDOW(self), area.x, area.y);
                return;
        }
        gint width = MIN(self->layout->width, MAX(1, area.width));
        if (self->layout->raised && self->layout->categories == GTK_POS_TOP) {
                /* All categories in view: the window grows with them as far as the
                 * screen allows, and only then they scroll. */
                gint needed = 0;
                gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->categories_scroll),
                                               GTK_POLICY_NEVER, GTK_POLICY_NEVER);
                gtk_widget_get_preferred_width(GTK_WIDGET(self), &needed, NULL);
                if (needed > area.width)
                        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->categories_scroll),
                                                       GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
                width = CLAMP(needed, width, MAX(1, area.width));
        }
        gint height = MIN(self->layout->height, MAX(1, area.height));
        gtk_window_resize(GTK_WINDOW(self), width, height);
        if (self->layout->centered) x = area.x + (area.width - width) / 2;
        else if (base->position == GTK_POS_LEFT) x += pw;
        else if (base->position == GTK_POS_RIGHT) x -= width;
        if (base->position == GTK_POS_TOP) y += ph;
        else if (base->position == GTK_POS_BOTTOM) y -= height;
        if (self->layout->centered && !g_str_equal(self->layout->id, "win11"))
                y = area.y + (area.height - height) / 2;
        x = CLAMP(x, area.x, area.x + area.width - width);
        y = CLAMP(y, area.y, area.y + area.height - height);
        gtk_window_move(GTK_WINDOW(self), x, y);
}

static GtkWidget *first_result(BriskLayoutWindow *self)
{
        GList *children = gtk_container_get_children(GTK_CONTAINER(self->apps));
        GtkWidget *result = NULL;
        for (GList *p = children; p; p = p->next)
                if (gtk_widget_get_visible(p->data) && gtk_widget_get_child_visible(p->data)) {
                        result = p->data;
                        break;
                }
        g_list_free(children);
        return result;
}

static gboolean layout_keys(GtkWidget *widget, GdkEventKey *event, gpointer data)
{
        BriskLayoutWindow *self = data;
        BriskMenuWindow *base = BRISK_MENU_WINDOW(self);
        GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(self));
        (void)widget;
        if (BRISK_IS_MENU_ENTRY_BUTTON(focus) &&
            (event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter || event->keyval == GDK_KEY_space)) {
                brisk_menu_entry_button_launch(BRISK_MENU_ENTRY_BUTTON(focus));
                return TRUE;
        }
        if (focus == base->search && event->keyval == GDK_KEY_Down) {
                GtkWidget *row = first_result(self);
                if (row) gtk_widget_grab_focus(row);
                return TRUE;
        }
        if ((event->keyval == GDK_KEY_Menu ||
             (event->keyval == GDK_KEY_F10 && (event->state & GDK_SHIFT_MASK))) &&
            (GTK_IS_FLOW_BOX_CHILD(focus) || BRISK_IS_MENU_ENTRY_BUTTON(focus))) {
                GtkWidget *button = GTK_IS_FLOW_BOX_CHILD(focus) ? gtk_bin_get_child(GTK_BIN(focus)) : focus;
                BriskItem *item = NULL;
                g_object_get(button, "item", &item, NULL);
                brisk_menu_window_show_context(base, item, BRISK_MENU_ENTRY_BUTTON(button));
                return TRUE;
        }
        return FALSE;
}

static void open_place(GtkButton *button, gpointer data)
{
        BriskMenuWindow *base = data;
        const gchar *uri = g_object_get_data(G_OBJECT(button), "uri");
        const gchar *command = g_object_get_data(G_OBJECT(button), "command");
        GError *error = NULL;
        gboolean ok = FALSE;
        if (command) {
                GAppInfo *app = g_app_info_create_from_commandline(command, NULL, G_APP_INFO_CREATE_NONE, &error);
                if (app) { ok = g_app_info_launch(app, NULL, NULL, &error); g_object_unref(app); }
        } else if (uri) ok = g_app_info_launch_default_for_uri(uri, NULL, &error);
        if (ok) gtk_widget_hide(GTK_WIDGET(base));
        if (error) { g_warning("Cannot open place: %s", error->message); g_error_free(error); }
}

/* A place opens a folder or location (uri) or runs a tool (command). The Start
 * menus of Windows XP and 7 show an icon beside each; other layouts a button. */
static void add_place_full(BriskLayoutWindow *self, GtkWidget *box, const gchar *name,
                           const gchar *icon, const gchar *uri, const gchar *command)
{
        if (!uri && !command) return;
        GtkWidget *button = gtk_button_new_with_label(name);
        if (self->layout->start_menu && icon) {
                GtkWidget *image = gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_LARGE_TOOLBAR);
                gtk_button_set_image(GTK_BUTTON(button), image);
                gtk_button_set_always_show_image(GTK_BUTTON(button), TRUE);
                gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
                gtk_widget_set_halign(gtk_bin_get_child(GTK_BIN(button)), GTK_ALIGN_START);
        }
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "place");
        if (uri) g_object_set_data_full(G_OBJECT(button), "uri", g_strdup(uri), g_free);
        if (command) g_object_set_data_full(G_OBJECT(button), "command", g_strdup(command), g_free);
        g_signal_connect(button, "clicked", G_CALLBACK(open_place), self);
        gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
}

static void add_place(BriskLayoutWindow *self, GtkWidget *box, const gchar *name,
                      const gchar *icon, const gchar *path)
{
        if (!path) return;
        gchar *uri = g_filename_to_uri(path, NULL, NULL);
        add_place_full(self, box, name, icon, uri, NULL);
        g_free(uri);
}

/* The user's picture (~/.face, as MATE and LightDM use it) or a generic one. */
static GtkWidget *user_picture(gint size)
{
        gchar *face = g_build_filename(g_get_home_dir(), ".face", NULL);
        GtkWidget *image = NULL;
        GdkPixbuf *pixbuf = g_file_test(face, G_FILE_TEST_IS_REGULAR) ?
                gdk_pixbuf_new_from_file_at_scale(face, size, size, TRUE, NULL) : NULL;
        g_free(face);
        if (pixbuf) { image = gtk_image_new_from_pixbuf(pixbuf); g_object_unref(pixbuf); }
        else {
                image = gtk_image_new_from_icon_name("avatar-default", GTK_ICON_SIZE_DIALOG);
                gtk_image_set_pixel_size(GTK_IMAGE(image), size);
        }
        gtk_style_context_add_class(gtk_widget_get_style_context(image), "user-picture");
        return image;
}

static gboolean showing_all(BriskMenuWindow *base)
{
        return base->active_section &&
               g_str_equal(brisk_section_get_id(base->active_section), "all-items:main");
}

static void sync_all_button(BriskLayoutWindow *self)
{
        if (!self->all_button) return;
        gboolean all = showing_all(BRISK_MENU_WINDOW(self));
        const gchar *more = self->layout->heading ? _("All apps") : _("All Programs");
        gtk_button_set_label(GTK_BUTTON(self->all_button), all ? _("Back") : more);
        /* Windows 11 titles the full list "All apps" and the pins "Pinned". */
        if (self->heading)
                gtk_label_set_text(GTK_LABEL(self->heading), all ? _("All apps") : _(self->layout->heading));
        gtk_image_set_from_icon_name(GTK_IMAGE(gtk_button_get_image(GTK_BUTTON(self->all_button))),
                all ? "go-previous-symbolic" : "go-next-symbolic", GTK_ICON_SIZE_BUTTON);
}

/* "All Programs" / "All apps": the full list, and back to the pinned apps. */
static void all_clicked(GtkButton *button, gpointer data)
{
        BriskMenuWindow *base = data;
        (void)button;
        GtkWidget *all = g_hash_table_lookup(base->item_store, "all-items:main");
        if (showing_all(base)) brisk_menu_window_select_sections(base);
        else if (GTK_IS_TOGGLE_BUTTON(all)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(all), TRUE);
}

static GtkWidget *all_button_new(BriskLayoutWindow *self)
{
        GtkWidget *button = gtk_button_new_with_label("");
        gtk_button_set_image(GTK_BUTTON(button), gtk_image_new_from_icon_name("go-next-symbolic", GTK_ICON_SIZE_BUTTON));
        gtk_button_set_image_position(GTK_BUTTON(button), GTK_POS_RIGHT);
        gtk_button_set_always_show_image(GTK_BUTTON(button), TRUE);
        gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "all-apps");
        g_signal_connect(button, "clicked", G_CALLBACK(all_clicked), self);
        self->all_button = button;
        sync_all_button(self);
        return button;
}

static void favorites_clicked(GtkButton *button, gpointer data)
{
        BriskMenuWindow *base = data;
        (void)button;
        gtk_entry_set_text(GTK_ENTRY(base->search), "");
        brisk_menu_window_select_sections(base);
}

static void session_button_in(BriskLayoutWindow *self, GtkWidget *box, const gchar *icon,
                              const gchar *label, gboolean show_label, GCallback callback)
{
        GtkWidget *button = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
        if (show_label) {
                gtk_button_set_label(GTK_BUTTON(button), label);
                gtk_button_set_always_show_image(GTK_BUTTON(button), TRUE);
        }
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "session-button");
        gtk_widget_set_tooltip_text(button, label);
        atk_object_set_name(gtk_widget_get_accessible(button), label);
        gtk_box_pack_end(GTK_BOX(box), button, FALSE, FALSE, 0);
        g_signal_connect_swapped(button, "clicked", callback, self);
}

static void brisk_layout_window_class_init(BriskLayoutWindowClass *klass)
{
        BriskMenuWindowClass *base = BRISK_MENU_WINDOW_CLASS(klass);
        base->get_id = brisk_layout_window_get_id;
        base->get_display_name = brisk_layout_window_get_id;
        base->update_screen_position = brisk_layout_window_position;
        base->add_item = brisk_layout_window_add_item;
        base->add_section = brisk_layout_window_add_section;
        base->invalidate_filter = brisk_layout_window_invalidate_filter;
        base->reset = brisk_layout_window_reset;
        GTK_WIDGET_CLASS(klass)->show = brisk_layout_window_show;
        GTK_WIDGET_CLASS(klass)->destroy = brisk_layout_window_destroy;
        GTK_WIDGET_CLASS(klass)->hide = brisk_layout_window_hide;
}

static void brisk_layout_window_init(BriskLayoutWindow *self)
{
        BriskMenuWindow *base = BRISK_MENU_WINDOW(self);
        gchar *name = g_settings_get_string(base->settings, "layout");
        self->layout = brisk_layout_lookup(name);
        g_free(name);
        /* The applet only constructs this view for validated non-default values. */
        g_assert(self->layout != NULL);
        const BriskLayout *p = self->layout;
        gboolean horizontal = p->categories == GTK_POS_TOP || p->categories == GTK_POS_BOTTOM;
        GtkStyleContext *style = gtk_widget_get_style_context(GTK_WIDGET(self));
        gtk_style_context_add_class(style, BRISK_STYLE_MAIN);
        gtk_style_context_add_class(style, "brisk-layout");
        gtk_style_context_add_class(style, p->id);
        gtk_window_set_default_size(GTK_WINDOW(self), p->width, p->height);
        brisk_menu_window_configure_grabs(base);

        {
                /* Glass where the original has it (Aero, acrylic, Launchpad): an
                 * alpha window under a compositor, marked "composited" so theme
                 * CSS uses translucent panes only where they can show through.
                 * Without a compositor every layout stays opaque. */
                GdkScreen *screen = gtk_widget_get_screen(GTK_WIDGET(self));
                GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
                if (visual && gdk_screen_is_composited(screen)) {
                        gtk_widget_set_visual(GTK_WIDGET(self), visual);
                        gtk_style_context_add_class(style, "composited");
                }
        }
        GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gtk_container_set_border_width(GTK_CONTAINER(root), p->raised ? 4 : p->start_menu ? 0 : p->fullscreen ? 48 : 12);
        gtk_container_add(GTK_CONTAINER(self), root);
        if (p->raised) {
                GtkWidget *title = gtk_label_new(g_str_equal(p->id, "win311") ? _("Program Manager") : _("Express Menu"));
                gtk_style_context_add_class(gtk_widget_get_style_context(title), "title");
                gtk_box_pack_start(GTK_BOX(root), title, FALSE, FALSE, 4);
        }
        if (p->start_menu && g_str_equal(p->id, "winxp")) {
                /* Windows XP: the user's picture and name in the blue header. */
                GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
                gtk_widget_set_name(header, "layout-user");
                gtk_style_context_add_class(gtk_widget_get_style_context(header), "title");
                gtk_box_pack_start(GTK_BOX(header), user_picture(48), FALSE, FALSE, 0);
                GtkWidget *name = gtk_label_new(display_name());
                gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_END);
                gtk_box_pack_start(GTK_BOX(header), name, FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(root), header, FALSE, FALSE, 0);
        }
        base->search = gtk_search_entry_new();
        gtk_widget_set_name(base->search, "layout-search");
        gtk_entry_set_placeholder_text(GTK_ENTRY(base->search),
                p->start_menu ? _("Search programs and files") : _("Type to search…"));
        g_signal_connect_swapped(base->search, "changed", G_CALLBACK(brisk_menu_window_search), self);
        g_signal_connect_swapped(base->search, "activate", G_CALLBACK(brisk_layout_window_key_activate), self);
        if (p->fullscreen) {
                gtk_widget_set_halign(base->search, GTK_ALIGN_CENTER);
                /* Android has a wide search bar over its app drawer. */
                gtk_entry_set_width_chars(GTK_ENTRY(base->search), g_str_equal(p->id, "android") ? 60 : 28);
        }
        if (!p->search_bottom) gtk_box_pack_start(GTK_BOX(root), base->search, FALSE, FALSE, 0);

        self->categories_scroll = gtk_scrolled_window_new(NULL, NULL);
        gtk_widget_set_name(self->categories_scroll, "layout-categories");
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->categories_scroll),
                horizontal ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER,
                horizontal ? GTK_POLICY_NEVER : GTK_POLICY_AUTOMATIC);
        /* Layouts without a category bar keep the radios (filtering, the All
         * switch, keyboard) but never show them, as their originals do. */
        if (!brisk_layout_has_categories(p)) gtk_widget_set_no_show_all(self->categories_scroll, TRUE);
        base->section_box_holder = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 4);
        gtk_style_context_add_class(gtk_widget_get_style_context(base->section_box_holder), BRISK_STYLE_SIDEBAR);
        gtk_container_add(GTK_CONTAINER(self->categories_scroll), base->section_box_holder);
        if (p->raised && p->categories == GTK_POS_TOP) {
                self->first_column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
                gtk_box_pack_start(GTK_BOX(base->section_box_holder), self->first_column, FALSE, FALSE, 0);
        }
        base->section_box_leader = gtk_radio_button_new(NULL);
        gtk_widget_set_no_show_all(base->section_box_leader, TRUE);
        gtk_box_pack_start(GTK_BOX(base->section_box_holder), base->section_box_leader, FALSE, FALSE, 0);
        if (p->categories == GTK_POS_TOP)
                gtk_box_pack_start(GTK_BOX(root), self->categories_scroll, FALSE, FALSE, 0);
        if (p->heading) {
                /* Windows 11: "Pinned" over the grid, "All apps >" at its right. */
                GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
                gtk_widget_set_name(row, "layout-heading");
                GtkWidget *title = gtk_label_new(_(p->heading));
                self->heading = title;
                gtk_style_context_add_class(gtk_widget_get_style_context(title), "heading");
                gtk_box_pack_start(GTK_BOX(row), title, FALSE, FALSE, 0);
                gtk_box_pack_end(GTK_BOX(row), all_button_new(self), FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(root), row, FALSE, FALSE, 0);
        }

        self->body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, p->raised ? 4 : p->start_menu ? 0 : 12);
        gtk_box_pack_start(GTK_BOX(root), self->body, TRUE, TRUE, 0);
        if (p->rail) {
                self->rail = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
                gtk_widget_set_name(self->rail, "layout-favorites-rail");
                GtkWidget *favorites = gtk_button_new_from_icon_name("starred-symbolic", GTK_ICON_SIZE_BUTTON);
                gtk_widget_set_tooltip_text(favorites, _("Favorites"));
                atk_object_set_name(gtk_widget_get_accessible(favorites), _("Favorites"));
                g_signal_connect(favorites, "clicked", G_CALLBACK(favorites_clicked), self);
                gtk_box_pack_start(GTK_BOX(self->rail), favorites, FALSE, FALSE, 0);
                GtkWidget *rail_scroll = gtk_scrolled_window_new(NULL, NULL);
                gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(rail_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
                self->rail_apps = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
                gtk_container_add(GTK_CONTAINER(rail_scroll), self->rail_apps);
                gtk_box_pack_start(GTK_BOX(self->rail), rail_scroll, TRUE, TRUE, 0);
                gtk_box_pack_start(GTK_BOX(self->body), self->rail, FALSE, FALSE, 0);
        }
        GtkWidget *side = gtk_box_new(GTK_ORIENTATION_VERTICAL, p->start_menu ? 2 : 8);
        gtk_widget_set_name(side, "layout-side");
        if (!horizontal) {
                if (p->start_menu && g_str_equal(p->id, "win7")) {
                        /* Windows 7: the picture over the right column, then the user's name. */
                        GtkWidget *picture = user_picture(48);
                        gtk_widget_set_halign(picture, GTK_ALIGN_CENTER);
                        gtk_box_pack_start(GTK_BOX(side), picture, FALSE, FALSE, 8);
                        add_place(self, side, display_name(), NULL, g_get_home_dir());
                }
                gtk_box_pack_start(GTK_BOX(side), self->categories_scroll, TRUE, TRUE, 0);
                if (p->categories == GTK_POS_LEFT)
                        gtk_box_pack_start(GTK_BOX(self->body), side, FALSE, FALSE, 0);
        } else gtk_widget_destroy(side);

        GtkWidget *left = self->body;
        if (p->start_menu) {
                /* The white left column: pinned apps, then "All Programs". */
                left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
                gtk_widget_set_name(left, "layout-start-left");
                gtk_box_pack_start(GTK_BOX(self->body), left, TRUE, TRUE, 0);
        }
        self->apps_scroll = gtk_scrolled_window_new(NULL, NULL);
        gtk_widget_set_name(self->apps_scroll, "layout-applications");
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->apps_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(self->apps_scroll), p->raised ? GTK_SHADOW_IN : GTK_SHADOW_NONE);
        gtk_box_pack_start(GTK_BOX(left), self->apps_scroll, TRUE, TRUE, 0);
        if (p->start_menu) {
                GtkWidget *more = all_button_new(self);
                gtk_widget_set_halign(more, GTK_ALIGN_END);
                gtk_box_pack_start(GTK_BOX(left), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);
                gtk_box_pack_start(GTK_BOX(left), more, FALSE, FALSE, 2);
        }
        self->apps = gtk_flow_box_new();
        style = gtk_widget_get_style_context(self->apps);
        gtk_style_context_add_class(style, BRISK_STYLE_APPS_LIST);
        gtk_style_context_add_class(style, "view");
        gtk_style_context_add_class(style, "content-view");
        gtk_container_add(GTK_CONTAINER(self->apps_scroll), self->apps);
        gtk_widget_set_valign(self->apps, GTK_ALIGN_START);
        if (p->fullscreen) {
                /* Launchpad and GNOME spread their columns over the screen. */
                gtk_widget_set_halign(self->apps, GTK_ALIGN_FILL);
                gtk_widget_set_margin_top(self->apps, 32);
        }
        gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(self->apps), 1);
        self->icon_size = 72;
        gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(self->apps), p->columns);
        gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(self->apps), TRUE);
        gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(self->apps), p->raised ? 2 : p->fullscreen ? 40 : 8);
        gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(self->apps), p->columns == 1 ? 0 : p->fullscreen ? 32 : 8);
        gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(self->apps), GTK_SELECTION_SINGLE);
        gtk_flow_box_set_activate_on_single_click(GTK_FLOW_BOX(self->apps), TRUE);
        g_signal_connect_swapped(self->apps, "child-activated", G_CALLBACK(brisk_layout_window_activated), self);
        if (p->categories == GTK_POS_RIGHT)
                gtk_box_pack_start(GTK_BOX(self->body), side, FALSE, FALSE, 0);
        if (p->places && g_str_equal(p->id, "winxp")) {
                add_place(self, side, _("My Documents"), "folder-documents", g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS));
                add_place(self, side, _("My Pictures"), "folder-pictures", g_get_user_special_dir(G_USER_DIRECTORY_PICTURES));
                add_place(self, side, _("My Music"), "folder-music", g_get_user_special_dir(G_USER_DIRECTORY_MUSIC));
                add_place_full(self, side, _("My Computer"), "computer", "computer:///", NULL);
                gtk_box_pack_start(GTK_BOX(side), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 4);
                add_place_full(self, side, _("Control Panel"), "preferences-system", NULL, "mate-control-center");
        } else if (p->places) {
                add_place(self, side, _("Documents"), "folder-documents", g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS));
                add_place(self, side, _("Pictures"), "folder-pictures", g_get_user_special_dir(G_USER_DIRECTORY_PICTURES));
                add_place(self, side, _("Music"), "folder-music", g_get_user_special_dir(G_USER_DIRECTORY_MUSIC));
                gtk_box_pack_start(GTK_BOX(side), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 4);
                add_place_full(self, side, _("Computer"), "computer", "computer:///", NULL);
                add_place_full(self, side, _("Control Panel"), "preferences-system", NULL, "mate-control-center");
        }
        if (p->categories == GTK_POS_BOTTOM)
                gtk_box_pack_start(GTK_BOX(root), self->categories_scroll, FALSE, FALSE, 0);
        if (p->search_bottom && !p->start_menu) gtk_box_pack_start(GTK_BOX(root), base->search, FALSE, FALSE, 0);

        self->footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_name(self->footer, "layout-session");
        gtk_box_pack_end(GTK_BOX(root), self->footer, FALSE, FALSE, 0);
        if (p->start_menu) {
                /* Search sits bottom-left; labelled session buttons bottom-right. */
                gtk_entry_set_width_chars(GTK_ENTRY(base->search), 22);
                gtk_box_pack_start(GTK_BOX(self->footer), base->search, FALSE, FALSE, 0);
                if (g_str_equal(p->id, "winxp")) {
                        session_button_in(self, self->footer, "system-shutdown", _("Turn Off Computer"), TRUE,
                                          G_CALLBACK(brisk_menu_window_shutdown));
                        session_button_in(self, self->footer, "system-log-out", _("Log Off"), TRUE,
                                          G_CALLBACK(brisk_menu_window_logout));
                } else {
                        session_button_in(self, self->footer, "system-lock-screen-symbolic", _("Lock screen"), FALSE,
                                          G_CALLBACK(brisk_menu_window_lock));
                        session_button_in(self, self->footer, "system-log-out-symbolic", _("Log out"), FALSE,
                                          G_CALLBACK(brisk_menu_window_logout));
                        session_button_in(self, self->footer, "system-shutdown-symbolic", _("Shut down"), TRUE,
                                          G_CALLBACK(brisk_menu_window_shutdown));
                }
        } else {
                GtkWidget *user = gtk_label_new(display_name());
                gtk_label_set_ellipsize(GTK_LABEL(user), PANGO_ELLIPSIZE_END);
                gtk_box_pack_start(GTK_BOX(self->footer), user, TRUE, TRUE, 0);
                GtkWidget *box = p->rail ? self->rail : self->footer;
                session_button_in(self, box, "system-shutdown-symbolic", _("Shut down"), FALSE,
                                  G_CALLBACK(brisk_menu_window_shutdown));
                session_button_in(self, box, "system-log-out-symbolic", _("Log out"), FALSE,
                                  G_CALLBACK(brisk_menu_window_logout));
                session_button_in(self, box, "system-lock-screen-symbolic", _("Lock screen"), FALSE,
                                  G_CALLBACK(brisk_menu_window_lock));
        }
        /* Launchpad, GNOME's grid and Mint's menu have no session bar. */
        if (!brisk_layout_has_footer(p)) gtk_widget_set_no_show_all(self->footer, TRUE);
        g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, (GSourceFunc)brisk_menu_window_setup_session,
                        g_object_ref(self), g_object_unref);
        brisk_layout_window_set_filters_enabled(self, TRUE);
        g_signal_connect(self, "key-press-event", G_CALLBACK(layout_keys), self);
        g_signal_connect(self, "key-press-event", G_CALLBACK(brisk_menu_window_key_press), NULL);
        g_signal_connect(self, "key-release-event", G_CALLBACK(brisk_menu_window_key_release), NULL);
        brisk_menu_window_init_backends(base);
        gtk_widget_show_all(root);
}

BriskMenuWindow *brisk_layout_window_new(GtkWidget *relative_to)
{
        return g_object_new(BRISK_TYPE_LAYOUT_WINDOW, "type", GTK_WINDOW_POPUP,
                            "relative-to", relative_to, NULL);
}
