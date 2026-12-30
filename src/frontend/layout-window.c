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
        /* id       width height columns categories    bottom center places rail raised */
        {"win311",   640, 460, 4, GTK_POS_TOP,    TRUE,  FALSE, FALSE, FALSE, TRUE},
        {"winxp",    580, 580, 1, GTK_POS_RIGHT,  TRUE,  FALSE, TRUE,  FALSE, FALSE},
        {"win7",     560, 600, 1, GTK_POS_RIGHT,  TRUE,  FALSE, TRUE,  FALSE, FALSE},
        {"win11",    760, 660, 6, GTK_POS_TOP,    FALSE, TRUE,  FALSE, FALSE, FALSE},
        {"macos",    900, 640, 6, GTK_POS_BOTTOM, FALSE, TRUE,  FALSE, FALSE, FALSE},
        {"ubuntu",   960, 680, 6, GTK_POS_LEFT,   FALSE, TRUE,  FALSE, FALSE, FALSE},
        {"mint",     740, 560, 1, GTK_POS_LEFT,   TRUE,  FALSE, FALSE, TRUE,  FALSE},
        {"android",  480, 700, 4, GTK_POS_TOP,    TRUE,  TRUE,  FALSE, FALSE, FALSE},
        {"geoworks", 460, 520, 1, GTK_POS_LEFT,   TRUE,  FALSE, FALSE, FALSE, TRUE},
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

static void select_initial_section(BriskMenuWindow *base)
{
        const gchar *id = BRISK_LAYOUT_WINDOW(base)->layout->id;
        if (g_str_equal(id, "macos") || g_str_equal(id, "ubuntu") || g_str_equal(id, "android")) {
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
                gint size = g_str_equal(id, "macos") || g_str_equal(id, "ubuntu") ? 72 : 48;
                gtk_image_set_pixel_size(GTK_IMAGE(BRISK_DASH_ENTRY_BUTTON(button)->image), size);
        }
        if (view->layout->raised) {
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

        button = brisk_classic_category_button_new(section);
        gtk_radio_button_join_group(GTK_RADIO_BUTTON(button),
                                    GTK_RADIO_BUTTON(self->section_box_leader));
        gtk_box_pack_start(GTK_BOX(box_target), button, FALSE, FALSE, 0);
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
        gint width = MIN(self->layout->width, MAX(1, area.width));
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
        const gchar *path = g_object_get_data(G_OBJECT(button), "path");
        gchar *uri = g_filename_to_uri(path, NULL, NULL);
        GError *error = NULL;
        if (uri && g_app_info_launch_default_for_uri(uri, NULL, &error))
                gtk_widget_hide(GTK_WIDGET(base));
        if (error) { g_warning("Cannot open place: %s", error->message); g_error_free(error); }
        g_free(uri);
}

static void add_place(BriskLayoutWindow *self, GtkWidget *box, const gchar *name, const gchar *path)
{
        if (!path) return;
        GtkWidget *button = gtk_button_new_with_label(name);
        g_object_set_data_full(G_OBJECT(button), "path", g_strdup(path), g_free);
        g_signal_connect(button, "clicked", G_CALLBACK(open_place), self);
        gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
}

static void favorites_clicked(GtkButton *button, gpointer data)
{
        BriskMenuWindow *base = data;
        (void)button;
        gtk_entry_set_text(GTK_ENTRY(base->search), "");
        brisk_menu_window_select_sections(base);
}

static void session_button(BriskLayoutWindow *self, const gchar *icon, const gchar *label,
                           GCallback callback)
{
        GtkWidget *button = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "session-button");
        gtk_widget_set_tooltip_text(button, label);
        atk_object_set_name(gtk_widget_get_accessible(button), label);
        gtk_box_pack_end(GTK_BOX(self->footer), button, FALSE, FALSE, 0);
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

        GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        gtk_container_set_border_width(GTK_CONTAINER(root), p->raised ? 4 : 12);
        gtk_container_add(GTK_CONTAINER(self), root);
        if (p->raised || p->places) {
                GtkWidget *title = gtk_label_new(p->raised ?
                    (g_str_equal(p->id, "win311") ? _("Program Manager") : _("Express Menu")) : g_get_real_name());
                gtk_style_context_add_class(gtk_widget_get_style_context(title), "title");
                gtk_box_pack_start(GTK_BOX(root), title, FALSE, FALSE, 4);
        }
        base->search = gtk_search_entry_new();
        gtk_widget_set_name(base->search, "layout-search");
        gtk_entry_set_placeholder_text(GTK_ENTRY(base->search), _("Type to search…"));
        g_signal_connect_swapped(base->search, "changed", G_CALLBACK(brisk_menu_window_search), self);
        g_signal_connect_swapped(base->search, "activate", G_CALLBACK(brisk_layout_window_key_activate), self);
        if (!p->search_bottom) gtk_box_pack_start(GTK_BOX(root), base->search, FALSE, FALSE, 0);

        self->categories_scroll = gtk_scrolled_window_new(NULL, NULL);
        gtk_widget_set_name(self->categories_scroll, "layout-categories");
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->categories_scroll),
                horizontal ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER,
                horizontal ? GTK_POLICY_NEVER : GTK_POLICY_AUTOMATIC);
        base->section_box_holder = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 4);
        gtk_style_context_add_class(gtk_widget_get_style_context(base->section_box_holder), BRISK_STYLE_SIDEBAR);
        gtk_container_add(GTK_CONTAINER(self->categories_scroll), base->section_box_holder);
        base->section_box_leader = gtk_radio_button_new(NULL);
        gtk_widget_set_no_show_all(base->section_box_leader, TRUE);
        gtk_box_pack_start(GTK_BOX(base->section_box_holder), base->section_box_leader, FALSE, FALSE, 0);
        if (p->categories == GTK_POS_TOP)
                gtk_box_pack_start(GTK_BOX(root), self->categories_scroll, FALSE, FALSE, 0);

        self->body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, p->raised ? 4 : 12);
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
        GtkWidget *side = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
        if (!horizontal) {
                gtk_box_pack_start(GTK_BOX(side), self->categories_scroll, TRUE, TRUE, 0);
                if (p->categories == GTK_POS_LEFT)
                        gtk_box_pack_start(GTK_BOX(self->body), side, FALSE, FALSE, 0);
        } else gtk_widget_destroy(side);

        self->apps_scroll = gtk_scrolled_window_new(NULL, NULL);
        gtk_widget_set_name(self->apps_scroll, "layout-applications");
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(self->apps_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(self->apps_scroll), p->raised ? GTK_SHADOW_IN : GTK_SHADOW_NONE);
        gtk_box_pack_start(GTK_BOX(self->body), self->apps_scroll, TRUE, TRUE, 0);
        self->apps = gtk_flow_box_new();
        style = gtk_widget_get_style_context(self->apps);
        gtk_style_context_add_class(style, BRISK_STYLE_APPS_LIST);
        gtk_style_context_add_class(style, "view");
        gtk_style_context_add_class(style, "content-view");
        gtk_container_add(GTK_CONTAINER(self->apps_scroll), self->apps);
        gtk_widget_set_valign(self->apps, GTK_ALIGN_START);
        gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(self->apps), 1);
        gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(self->apps), p->columns);
        gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(self->apps), TRUE);
        gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(self->apps), p->raised ? 2 : 8);
        gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(self->apps), p->columns == 1 ? 0 : 8);
        gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(self->apps), GTK_SELECTION_SINGLE);
        gtk_flow_box_set_activate_on_single_click(GTK_FLOW_BOX(self->apps), TRUE);
        g_signal_connect_swapped(self->apps, "child-activated", G_CALLBACK(brisk_layout_window_activated), self);
        if (p->categories == GTK_POS_RIGHT)
                gtk_box_pack_start(GTK_BOX(self->body), side, FALSE, FALSE, 0);
        if (p->places) {
                add_place(self, side, _("Home"), g_get_home_dir());
                add_place(self, side, _("Documents"), g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS));
                add_place(self, side, _("Pictures"), g_get_user_special_dir(G_USER_DIRECTORY_PICTURES));
        }
        if (p->categories == GTK_POS_BOTTOM)
                gtk_box_pack_start(GTK_BOX(root), self->categories_scroll, FALSE, FALSE, 0);
        if (p->search_bottom) gtk_box_pack_start(GTK_BOX(root), base->search, FALSE, FALSE, 0);

        self->footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_name(self->footer, "layout-session");
        gtk_box_pack_end(GTK_BOX(root), self->footer, FALSE, FALSE, 0);
        GtkWidget *user = gtk_label_new(g_get_real_name());
        gtk_label_set_ellipsize(GTK_LABEL(user), PANGO_ELLIPSIZE_END);
        gtk_box_pack_start(GTK_BOX(self->footer), user, TRUE, TRUE, 0);
        session_button(self, "system-shutdown-symbolic", _("Shut down"), G_CALLBACK(brisk_menu_window_shutdown));
        session_button(self, "system-log-out-symbolic", _("Log out"), G_CALLBACK(brisk_menu_window_logout));
        session_button(self, "system-lock-screen-symbolic", _("Lock screen"), G_CALLBACK(brisk_menu_window_lock));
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
