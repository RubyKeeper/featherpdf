#include "app.h"
#include <math.h>
#include <stdlib.h>

static void set_drawing_cursor(AppState *app, GdkCursor *cursor) {
    GdkWindow *win = gtk_widget_get_window(app->drawing_area);
    if (win) gdk_window_set_cursor(win, cursor);
}

static gboolean is_safe_uri_scheme(const char *uri) {
    return (g_ascii_strncasecmp(uri, "http://", 7) == 0 ||
            g_ascii_strncasecmp(uri, "https://", 8) == 0 ||
            g_ascii_strncasecmp(uri, "mailto:", 7) == 0);
}

int find_page_at_point(AppState *app, double x, double y) {
    double doc_x = x - app->doc_origin_x;
    double doc_y = y - app->doc_origin_y;

    if (app->view_mode == VIEW_CONTINUOUS) {
        int lo = 0, hi = app->page_count - 1;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            double rw, rh;
            get_rotated_page_size(app, mid, &rw, &rh);
            double top = app->layouts[mid].y;
            double bottom = top + rh * app->zoom;
            if (doc_y < top) {
                hi = mid - 1;
            } else if (doc_y > bottom) {
                lo = mid + 1;
            } else {
                return mid;
            }
        }
        return app->current_page;
    } else if (app->view_mode == VIEW_FACING && app->current_page + 1 < app->page_count) {
        if (doc_x >= app->layouts[app->current_page + 1].x) {
            return app->current_page + 1;
        }
    }
    return app->current_page;
}

static void widget_to_unrotated_page(const AppState *app, int page_idx,
                                     double wx, double wy, double *ux, double *uy) {
    const PageLayout *pl = &app->layouts[page_idx];
    double doc_x = wx - app->doc_origin_x;
    double doc_y = wy - app->doc_origin_y;
    double rx = (doc_x - pl->x) / app->zoom;
    double ry = (doc_y - pl->y) / app->zoom;
    page_rotated_to_unrotated(app, page_idx, rx, ry, ux, uy);
}

gboolean on_button_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    if (!app->doc || !app->layouts) return FALSE;

    if (event->button == 2 || (event->button == 1 && app->space_pressed)) {
        app->is_panning = TRUE;
        app->pan_start_x = event->x;
        app->pan_start_y = event->y;
        app->pan_scroll_x = app->hadj ? gtk_adjustment_get_value(app->hadj) : 0.0;
        app->pan_scroll_y = app->vadj ? gtk_adjustment_get_value(app->vadj) : 0.0;
        set_drawing_cursor(app, app->cursor_grab);
        return TRUE;
    }

    if (event->button != 1) return FALSE;

    int page_idx = find_page_at_point(app, event->x, event->y);
    double local_x, local_y;
    widget_to_unrotated_page(app, page_idx, event->x, event->y, &local_x, &local_y);

    app->is_selecting = TRUE;
    app->drag_moved = FALSE;
    app->sel_page = page_idx;
    app->sel_rect.x1 = local_x;
    app->sel_rect.y1 = local_y;
    app->sel_rect.x2 = local_x;
    app->sel_rect.y2 = local_y;
    app->prev_sel_rect = app->sel_rect;

    gtk_widget_queue_draw(app->drawing_area);
    return TRUE;
}

static void clamp_set_adjustment(GtkAdjustment *adj, double val) {
    if (!adj) return;
    double max_val = MAX(0.0, gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj));
    if (val < 0.0) val = 0.0;
    if (val > max_val) val = max_val;
    gtk_adjustment_set_value(adj, val);
}

gboolean on_motion_notify(GtkWidget *widget, GdkEventMotion *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    if (!app->doc || !app->layouts) return FALSE;

    if (app->is_panning) {
        double dx = app->pan_start_x - event->x;
        double dy = app->pan_start_y - event->y;
        clamp_set_adjustment(app->hadj, app->pan_scroll_x + dx);
        clamp_set_adjustment(app->vadj, app->pan_scroll_y + dy);
        return TRUE;
    }

    if (!app->is_selecting || app->sel_page < 0) {
        if (app->space_pressed) {
            set_drawing_cursor(app, app->cursor_grab);
        } else if (app->doc->get_link_at) {
            int page_idx = find_page_at_point(app, event->x, event->y);
            double ux, uy;
            widget_to_unrotated_page(app, page_idx, event->x, event->y, &ux, &uy);
            gboolean over_link = app->doc->get_link_at(app->doc, page_idx, ux, uy, NULL);
            set_drawing_cursor(app, over_link ? app->cursor_hand : NULL);
        }
        return FALSE;
    }

    PageLayout *pl = &app->layouts[app->sel_page];
    double ux, uy;
    widget_to_unrotated_page(app, app->sel_page, event->x, event->y, &ux, &uy);
    if (fabs(ux - app->sel_rect.x1) * app->zoom > 3.0 ||
        fabs(uy - app->sel_rect.y1) * app->zoom > 3.0) {
        app->drag_moved = TRUE;
    }

    app->sel_rect.x2 = ux;
    app->sel_rect.y2 = uy;

    if (app->rotation == 0) {
        double ox = app->doc_origin_x + pl->x;
        double oy = app->doc_origin_y + pl->y;

        double old_sy1 = oy + MIN(app->prev_sel_rect.y1, app->prev_sel_rect.y2) * app->zoom;
        double old_sy2 = oy + MAX(app->prev_sel_rect.y1, app->prev_sel_rect.y2) * app->zoom;

        double new_sy1 = oy + MIN(app->sel_rect.y1, app->sel_rect.y2) * app->zoom;
        double new_sy2 = oy + MAX(app->sel_rect.y1, app->sel_rect.y2) * app->zoom;

        double ry = MIN(old_sy1, new_sy1);
        double rw = pl->w * app->zoom;
        double rh = MAX(old_sy2, new_sy2) - ry;

        if (rw > 0 && rh > 0) {
            gtk_widget_queue_draw_area(app->drawing_area, (int)(ox - 1), (int)(ry - 1),
                                       (int)(rw + 2), (int)(rh + 2));
        }
    } else {
        gtk_widget_queue_draw(app->drawing_area);
    }

    app->prev_sel_rect = app->sel_rect;
    return TRUE;
}

gboolean on_button_release(GtkWidget *widget, GdkEventButton *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;

    if (app->is_panning && (event->button == 2 || event->button == 1)) {
        app->is_panning = FALSE;
        set_drawing_cursor(app, app->space_pressed ? app->cursor_grab : NULL);
        return TRUE;
    }

    if (event->button == 1 && app->is_selecting) {
        app->is_selecting = FALSE;

        if (!app->drag_moved) {
            gboolean handled_link = FALSE;
            if (app->doc && app->doc->get_link_at && app->sel_page >= 0) {
                double ux, uy;
                widget_to_unrotated_page(app, app->sel_page, event->x, event->y, &ux, &uy);
                DocLink link = {0};
                if (app->doc->get_link_at(app->doc, app->sel_page, ux, uy, &link)) {
                    app->sel_page = -1;
                    handled_link = TRUE;
                    if (link.type == DOC_LINK_PAGE && link.target_page >= 0) {
                        goto_page(app, link.target_page);
                        return TRUE;
                    } else if (link.type == DOC_LINK_URI && link.uri) {
                        if (is_safe_uri_scheme(link.uri)) {
                            gtk_show_uri_on_window(GTK_WINDOW(app->window), link.uri,
                                                   GDK_CURRENT_TIME, NULL);
                        }
                        g_free(link.uri);
                    }
                }
            }
            if (!handled_link) {
                app->sel_page = -1;
            }
        }
        gtk_widget_queue_draw(app->drawing_area);
    }
    return TRUE;
}

void on_page_entry_activated(GtkEntry *entry, gpointer user_data) {
    AppState *app = (AppState *)user_data;
    if (!app->doc) return;
    const char *text = gtk_entry_get_text(entry);
    char *endptr = NULL;
    long page = strtol(text, &endptr, 10);
    if (endptr != text && *endptr == '\0') {
        goto_page(app, (int)page - 1);
    }
    gtk_window_set_focus(GTK_WINDOW(app->window), NULL);
}

static void scroll_adjustment_by(GtkAdjustment *adj, double delta) {
    if (!adj || delta == 0.0) return;
    double max_val = MAX(0.0, gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj));
    double val = gtk_adjustment_get_value(adj) + delta;
    if (val < 0.0) val = 0.0;
    if (val > max_val) val = max_val;
    gtk_adjustment_set_value(adj, val);
}

gboolean on_scroll_event(GtkWidget *widget, GdkEventScroll *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;

    if (event->state & GDK_CONTROL_MASK) {
        if (event->direction == GDK_SCROLL_SMOOTH) {
            if (event->delta_y != 0.0) {
                double dy = CLAMP(event->delta_y, -3.0, 3.0);
                set_manual_zoom_at(app, app->zoom * pow(1.12, -dy), event->x, event->y);
                return TRUE;
            }
            return FALSE;
        }
        if (event->direction == GDK_SCROLL_UP) {
            set_manual_zoom_at(app, app->zoom * 1.12, event->x, event->y);
            return TRUE;
        } else if (event->direction == GDK_SCROLL_DOWN) {
            set_manual_zoom_at(app, app->zoom / 1.12, event->x, event->y);
            return TRUE;
        }
        return FALSE;
    }

    const double step = 48.0;
    double dx = 0.0, dy = 0.0;
    if (event->direction == GDK_SCROLL_SMOOTH) {
        dx = event->delta_x * step;
        dy = event->delta_y * step;
    } else if (event->direction == GDK_SCROLL_UP) {
        dy = -step;
    } else if (event->direction == GDK_SCROLL_DOWN) {
        dy = step;
    } else if (event->direction == GDK_SCROLL_LEFT) {
        dx = -step;
    } else if (event->direction == GDK_SCROLL_RIGHT) {
        dx = step;
    }

    if (event->state & GDK_SHIFT_MASK) {
        double tmp = dx;
        dx = dy;
        dy = tmp;
    }

    scroll_adjustment_by(app->vadj, dy);
    scroll_adjustment_by(app->hadj, dx);
    return TRUE;
}

gboolean on_vscroll_button_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    if (event->button == 1) {
        app->scrollbar_dragging = TRUE;
    }
    return FALSE;
}

gboolean on_vscroll_button_release(GtkWidget *widget, GdkEventButton *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    if (event->button == 1) {
        app->scrollbar_dragging = FALSE;
    }
    return FALSE;
}

static gboolean on_size_allocate_idle(gpointer user_data) {
    AppState *app = (AppState *)user_data;
    app->size_alloc_idle_id = 0;
    if (!app->doc || !app->drawing_area) return G_SOURCE_REMOVE;

    GtkAllocation alloc;
    gtk_widget_get_allocation(app->drawing_area, &alloc);
    gboolean scroll = app->pending_scroll_to_current &&
                      alloc.width > 50 && alloc.height > 50;
    if (scroll) {
        app->pending_scroll_to_current = FALSE;
    }
    update_view(app, scroll);
    return G_SOURCE_REMOVE;
}

void on_size_allocate(GtkWidget *widget, GdkRectangle *alloc, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    if (alloc->width == app->last_alloc_w && alloc->height == app->last_alloc_h) {
        return;
    }
    app->last_alloc_w = alloc->width;
    app->last_alloc_h = alloc->height;
    if (app->doc && app->size_alloc_idle_id == 0) {
        app->size_alloc_idle_id = g_idle_add_full(G_PRIORITY_HIGH_IDLE + 15,
                                                  on_size_allocate_idle, app, NULL);
    }
}

static guint normalize_keyval(GtkWidget *window, const GdkEventKey *event) {
    if (event->keyval <= 0x00ff || event->keyval >= 0xff00) {
        return event->keyval;
    }

    GdkKeymap *keymap = gdk_keymap_get_for_display(gtk_widget_get_display(window));
    GdkKeymapKey *keys = NULL;
    guint *keyvals = NULL;
    gint n_entries = 0;
    guint result = event->keyval;

    if (gdk_keymap_get_entries_for_keycode(keymap, event->hardware_keycode,
                                           &keys, &keyvals, &n_entries)) {
        int target_level = (event->state & GDK_SHIFT_MASK) ? 1 : 0;
        for (gint i = 0; i < n_entries; i++) {
            guint kv = keyvals[i];
            if (((kv >= 'a' && kv <= 'z') || (kv >= 'A' && kv <= 'Z')) &&
                keys[i].level == target_level) {
                result = kv;
                break;
            }
        }
        if (result == event->keyval) {
            for (gint i = 0; i < n_entries; i++) {
                guint kv = keyvals[i];
                if ((kv >= 'a' && kv <= 'z') || (kv >= 'A' && kv <= 'Z')) {
                    result = kv;
                    break;
                }
            }
        }
        g_free(keys);
        g_free(keyvals);
    }
    return result;
}

gboolean on_key_release(GtkWidget *widget, GdkEventKey *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    if (event->keyval == GDK_KEY_space) {
        app->space_pressed = FALSE;
        if (!app->is_panning) {
            set_drawing_cursor(app, NULL);
        }
    }
    return FALSE;
}

gboolean on_window_delete(GtkWidget *widget, GdkEvent *event, gpointer user_data) {
    (void)widget; (void)event;
    AppState *app = (AppState *)user_data;
    session_save_for_current(app);
    return FALSE;
}

void on_window_destroy(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    app->window = NULL;
    app->paned = NULL;
    app->toc_scrolled = NULL;
    app->toc_tree = NULL;
    app->btn_toc = NULL;
    app->btn_print = NULL;
    app->btn_single = NULL;
    app->btn_cont = NULL;
    app->btn_facing = NULL;
    app->btn_fit_w = NULL;
    app->btn_fit_p = NULL;
    app->btn_search = NULL;
    app->btn_dark = NULL;
    app->btn_recent = NULL;
    app->recent_menu = NULL;
    app->search_bar = NULL;
    app->search_entry = NULL;
    app->search_label = NULL;
    app->view_stack = NULL;
    app->recent_list = NULL;
    app->viewport_grid = NULL;
    app->drawing_area = NULL;
    app->hscrollbar = NULL;
    app->vscrollbar = NULL;
    app->hadj = NULL;
    app->vadj = NULL;
    app->page_label = NULL;
    app->page_entry = NULL;
    gtk_main_quit();
}

gboolean on_window_focus_out(GtkWidget *widget, GdkEventFocus *event, gpointer user_data) {
    (void)widget; (void)event;
    AppState *app = (AppState *)user_data;
    app->space_pressed = FALSE;
    if (!app->is_panning && app->drawing_area) {
        set_drawing_cursor(app, NULL);
    }
    return FALSE;
}

gboolean on_key_press(GtkWidget *widget, GdkEventKey *event, gpointer user_data) {
    (void)widget;
    AppState *app = (AppState *)user_data;
    gboolean ctrl = (event->state & GDK_CONTROL_MASK) != 0;
    gboolean alt = (event->state & GDK_MOD1_MASK) != 0;
    gboolean shift = (event->state & GDK_SHIFT_MASK) != 0;
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(app->window));
    gboolean in_editable = (focus != NULL && GTK_IS_EDITABLE(focus));
    guint kv = normalize_keyval(app->window, event);

    if (event->keyval == GDK_KEY_Escape) {
        if (focus == app->page_entry) {
            gtk_window_set_focus(GTK_WINDOW(app->window), NULL);
            return TRUE;
        }
        gtk_search_bar_set_search_mode(GTK_SEARCH_BAR(app->search_bar), FALSE);
        gtk_entry_set_text(GTK_ENTRY(app->search_entry), "");
        app->sel_page = -1;
        gtk_window_set_focus(GTK_WINDOW(app->window), NULL);
        ui_sync_toggles(app);
        gtk_widget_queue_draw(app->drawing_area);
        return TRUE;
    }

    if (ctrl && !alt) {
        switch (kv) {
            case GDK_KEY_o:
            case GDK_KEY_O:
                on_open_clicked(NULL, app);
                return TRUE;
            case GDK_KEY_f:
            case GDK_KEY_F:
                gtk_search_bar_set_search_mode(GTK_SEARCH_BAR(app->search_bar), TRUE);
                gtk_widget_grab_focus(app->search_entry);
                ui_sync_toggles(app);
                return TRUE;
            case GDK_KEY_c:
            case GDK_KEY_C:
                if (in_editable) return FALSE;
                copy_selected_text(app);
                return TRUE;
            case GDK_KEY_p:
            case GDK_KEY_P:
                print_document(app);
                return TRUE;
            case GDK_KEY_plus:
            case GDK_KEY_equal:
            case GDK_KEY_KP_Add:
                set_manual_zoom(app, app->zoom * 1.15);
                return TRUE;
            case GDK_KEY_minus:
            case GDK_KEY_KP_Subtract:
                set_manual_zoom(app, app->zoom / 1.15);
                return TRUE;
            case GDK_KEY_2:
                app->zoom_mode = ZOOM_FIT_WIDTH;
                update_view(app, FALSE);
                return TRUE;
            case GDK_KEY_0:
                app->zoom_mode = ZOOM_FIT_PAGE;
                update_view(app, FALSE);
                return TRUE;
            case GDK_KEY_6:
                app->view_mode = VIEW_SINGLE;
                update_view(app, TRUE);
                return TRUE;
            case GDK_KEY_7:
                app->view_mode = VIEW_CONTINUOUS;
                update_view(app, TRUE);
                return TRUE;
            case GDK_KEY_8:
                app->view_mode = VIEW_FACING;
                update_view(app, TRUE);
                return TRUE;
            case GDK_KEY_d:
            case GDK_KEY_D:
                if (shift) {
                    app->dark_mode = !app->dark_mode;
                    ui_sync_toggles(app);
                    gtk_widget_queue_draw(app->drawing_area);
                    return TRUE;
                }
                break;
        }
    }

    if (ctrl || alt) {
        return FALSE;
    }

    if (in_editable) {
        if (focus == app->search_entry &&
            (event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter)) {
            find_next(app, shift ? -1 : 1);
            return TRUE;
        }
        return FALSE;
    }

    switch (kv) {
        case GDK_KEY_space:
            app->space_pressed = TRUE;
            if (!app->is_panning) {
                set_drawing_cursor(app, app->cursor_grab);
            }
            return TRUE;
        case GDK_KEY_r:
            rotate_pages(app, 1);
            return TRUE;
        case GDK_KEY_R:
            rotate_pages(app, -1);
            return TRUE;
        case GDK_KEY_F5:
            if (app->current_path) load_document(app, app->current_path);
            return TRUE;
        case GDK_KEY_F11:
            app->is_fullscreen = !app->is_fullscreen;
            if (app->is_fullscreen) gtk_window_fullscreen(GTK_WINDOW(app->window));
            else gtk_window_unfullscreen(GTK_WINDOW(app->window));
            return TRUE;
        case GDK_KEY_F12:
            if (gtk_widget_get_visible(app->toc_scrolled)) {
                session_update_toc_position(app);
                gtk_widget_hide(app->toc_scrolled);
            } else {
                gtk_paned_set_position(GTK_PANED(app->paned), app->toc_position);
                gtk_widget_show(app->toc_scrolled);
            }
            ui_sync_toggles(app);
            return TRUE;
        case GDK_KEY_F3:
            find_next(app, shift ? -1 : 1);
            return TRUE;
        case GDK_KEY_Right:
        case GDK_KEY_Page_Down:
        case GDK_KEY_n:
            change_page(app, 1);
            return TRUE;
        case GDK_KEY_Left:
        case GDK_KEY_Page_Up:
        case GDK_KEY_p:
            change_page(app, -1);
            return TRUE;
        case GDK_KEY_plus:
        case GDK_KEY_equal:
        case GDK_KEY_KP_Add:
            set_manual_zoom(app, app->zoom * 1.15);
            return TRUE;
        case GDK_KEY_minus:
        case GDK_KEY_KP_Subtract:
            set_manual_zoom(app, app->zoom / 1.15);
            return TRUE;
        case GDK_KEY_Up:
            scroll_adjustment_by(app->vadj, -60.0);
            return TRUE;
        case GDK_KEY_Down:
            scroll_adjustment_by(app->vadj, 60.0);
            return TRUE;
        case GDK_KEY_Home:
            goto_page(app, 0);
            return TRUE;
        case GDK_KEY_End:
            goto_page(app, app->page_count - 1);
            return TRUE;
    }
    return FALSE;
}

void on_recent_item_activated(GtkRecentChooser *chooser, gpointer user_data) {
    AppState *app = (AppState *)user_data;
    gchar *uri = gtk_recent_chooser_get_current_uri(chooser);
    if (uri) {
        gchar *filename = g_filename_from_uri(uri, NULL, NULL);
        if (filename) {
            load_document(app, filename);
            g_free(filename);
        }
        g_free(uri);
    }
    gtk_menu_popdown(GTK_MENU(app->recent_menu));
}

void on_toc_btn(GtkToggleButton *b, gpointer d) {
    AppState *a = d;
    if (a->updating_ui) return;
    if (gtk_toggle_button_get_active(b)) {
        gtk_paned_set_position(GTK_PANED(a->paned), a->toc_position);
        gtk_widget_show(a->toc_scrolled);
    } else {
        session_update_toc_position(a);
        gtk_widget_hide(a->toc_scrolled);
    }
}

void on_prev_btn(GtkButton *b, gpointer d) { (void)b; change_page(d, -1); }
void on_next_btn(GtkButton *b, gpointer d) { (void)b; change_page(d, 1); }

void on_single_btn(GtkToggleButton *b, gpointer d) {
    (void)b;
    AppState *a = d;
    if (a->updating_ui) return;
    a->view_mode = VIEW_SINGLE;
    update_view(a, TRUE);
}

void on_cont_btn(GtkToggleButton *b, gpointer d) {
    (void)b;
    AppState *a = d;
    if (a->updating_ui) return;
    a->view_mode = VIEW_CONTINUOUS;
    update_view(a, TRUE);
}

void on_facing_btn(GtkToggleButton *b, gpointer d) {
    (void)b;
    AppState *a = d;
    if (a->updating_ui) return;
    a->view_mode = VIEW_FACING;
    update_view(a, TRUE);
}

void on_fit_w_btn(GtkToggleButton *b, gpointer d) {
    AppState *a = d;
    if (a->updating_ui) return;
    if (gtk_toggle_button_get_active(b)) {
        a->zoom_mode = ZOOM_FIT_WIDTH;
        update_view(a, FALSE);
    } else {
        a->zoom_mode = ZOOM_MANUAL;
        ui_sync_toggles(a);
    }
}

void on_fit_p_btn(GtkToggleButton *b, gpointer d) {
    AppState *a = d;
    if (a->updating_ui) return;
    if (gtk_toggle_button_get_active(b)) {
        a->zoom_mode = ZOOM_FIT_PAGE;
        update_view(a, FALSE);
    } else {
        a->zoom_mode = ZOOM_MANUAL;
        ui_sync_toggles(a);
    }
}

void on_zoom_in_btn(GtkButton *b, gpointer d) { (void)b; set_manual_zoom(d, ((AppState*)d)->zoom * 1.15); }
void on_zoom_out_btn(GtkButton *b, gpointer d) { (void)b; set_manual_zoom(d, ((AppState*)d)->zoom / 1.15); }
void on_rotate_btn(GtkButton *b, gpointer d) { (void)b; rotate_pages(d, 1); }

void on_search_btn(GtkToggleButton *b, gpointer d) {
    AppState *a = d;
    if (a->updating_ui) return;
    gboolean active = gtk_toggle_button_get_active(b);
    gtk_search_bar_set_search_mode(GTK_SEARCH_BAR(a->search_bar), active);
    if (active) {
        gtk_widget_grab_focus(a->search_entry);
    } else {
        gtk_entry_set_text(GTK_ENTRY(a->search_entry), "");
        gtk_window_set_focus(GTK_WINDOW(a->window), NULL);
    }
}

void on_dark_btn(GtkToggleButton *b, gpointer d) {
    AppState *a = d;
    if (a->updating_ui) return;
    a->dark_mode = gtk_toggle_button_get_active(b);
    gtk_widget_queue_draw(a->drawing_area);
}

void on_print_btn(GtkButton *b, gpointer d) { (void)b; print_document(d); }
void on_search_prev_btn(GtkButton *b, gpointer d) { (void)b; find_next(d, -1); }
void on_search_next_btn(GtkButton *b, gpointer d) { (void)b; find_next(d, 1); }
