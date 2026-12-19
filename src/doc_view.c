#include "app.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void search_matches_clear(AppState *app);

gboolean ensure_page_size(AppState *app, int page_idx) {
    if (!app->doc || !app->layouts || page_idx < 0 || page_idx >= app->page_count) {
        return FALSE;
    }
    if (app->layouts[page_idx].size_known) {
        return FALSE;
    }

    double w = 0.0, h = 0.0;
    app->doc->get_page_size(app->doc, page_idx, &w, &h);
    if (w <= 0.0 || h <= 0.0) {
        w = 595.0;
        h = 842.0;
    }

    gboolean changed = (w != app->layouts[page_idx].w || h != app->layouts[page_idx].h);
    app->layouts[page_idx].w = w;
    app->layouts[page_idx].h = h;
    app->layouts[page_idx].size_known = TRUE;
    return changed;
}

void get_rotated_page_size(const AppState *app, int page_idx, double *rw, double *rh) {
    const PageLayout *pl = &app->layouts[page_idx];
    if (app->rotation == 1 || app->rotation == 3) {
        *rw = pl->h;
        *rh = pl->w;
    } else {
        *rw = pl->w;
        *rh = pl->h;
    }
}

void page_rotated_to_unrotated(const AppState *app, int page_idx,
                               double rx, double ry, double *ux, double *uy) {
    const PageLayout *pl = &app->layouts[page_idx];
    switch (app->rotation) {
        case 1:
            *ux = ry;
            *uy = pl->h - rx;
            break;
        case 2:
            *ux = pl->w - rx;
            *uy = pl->h - ry;
            break;
        case 3:
            *ux = pl->w - ry;
            *uy = rx;
            break;
        default:
            *ux = rx;
            *uy = ry;
            break;
    }
}

static void page_unrotated_to_rotated(const AppState *app, int page_idx,
                                      double ux, double uy, double *rx, double *ry) {
    const PageLayout *pl = &app->layouts[page_idx];
    switch (app->rotation) {
        case 1:
            *rx = pl->h - uy;
            *ry = ux;
            break;
        case 2:
            *rx = pl->w - ux;
            *ry = pl->h - uy;
            break;
        case 3:
            *rx = uy;
            *ry = pl->w - ux;
            break;
        default:
            *rx = ux;
            *ry = uy;
            break;
    }
}

void apply_page_rotation_transform(cairo_t *cr, int rotation, double rw_px, double rh_px) {
    switch (rotation) {
        case 1:
            cairo_translate(cr, rw_px, 0.0);
            cairo_rotate(cr, G_PI_2);
            break;
        case 2:
            cairo_translate(cr, rw_px, rh_px);
            cairo_rotate(cr, G_PI);
            break;
        case 3:
            cairo_translate(cr, 0.0, rh_px);
            cairo_rotate(cr, -G_PI_2);
            break;
        default:
            break;
    }
}

static void recalculate_zoom(AppState *app) {
    if (!app->doc || app->zoom_mode == ZOOM_MANUAL || !app->layouts) return;

    GtkAllocation alloc;
    gtk_widget_get_allocation(app->drawing_area, &alloc);
    if (alloc.width <= 50 || alloc.height <= 50) return;

    double avail_w = alloc.width - 28.0;
    double avail_h = alloc.height - 24.0;

    double total_w = 0.0, max_h = 0.0;
    get_rotated_page_size(app, app->current_page, &total_w, &max_h);

    if (app->view_mode == VIEW_FACING && app->current_page + 1 < app->page_count) {
        double nw = 0.0, nh = 0.0;
        get_rotated_page_size(app, app->current_page + 1, &nw, &nh);
        total_w += nw + 12.0;
        if (nh > max_h) max_h = nh;
    }

    if (app->zoom_mode == ZOOM_FIT_WIDTH) {
        app->zoom = avail_w / total_w;
    } else if (app->zoom_mode == ZOOM_FIT_PAGE) {
        double zw = avail_w / total_w;
        double zh = avail_h / max_h;
        app->zoom = (zw < zh) ? zw : zh;
    }

    if (app->zoom < 0.2) app->zoom = 0.2;
    if (app->zoom > 6.0) app->zoom = 6.0;
}

static GArray *search_cache_get_or_load(AppState *app, int page_idx) {
    if (!app->doc || !app->search_query || !app->search_query[0]) return NULL;

    if (app->search_match_page == page_idx && app->search_matches) {
        return app->search_matches;
    }

    for (int i = 0; i < SEARCH_CACHE_SIZE; i++) {
        if (app->search_cache[i].page_idx == page_idx && app->search_cache[i].rects) {
            return app->search_cache[i].rects;
        }
    }

    GArray *rects = g_array_new(FALSE, FALSE, sizeof(DocRect));
    app->doc->find_text(app->doc, page_idx, app->search_query, rects);

    if (app->search_cache[0].rects) {
        g_array_free(app->search_cache[0].rects, TRUE);
    }
    for (int i = 0; i < SEARCH_CACHE_SIZE - 1; i++) {
        app->search_cache[i] = app->search_cache[i + 1];
    }
    app->search_cache[SEARCH_CACHE_SIZE - 1].page_idx = page_idx;
    app->search_cache[SEARCH_CACHE_SIZE - 1].rects = rects;
    return rects;
}

static void draw_search_highlights_for_page(AppState *app, cairo_t *cr, int page_idx) {
    GArray *rects = search_cache_get_or_load(app, page_idx);
    if (!rects || rects->len == 0) return;

    cairo_save(cr);
    cairo_scale(cr, app->zoom, app->zoom);
    for (guint i = 0; i < rects->len; i++) {
        DocRect *r = &g_array_index(rects, DocRect, i);
        if (page_idx == app->search_match_page && (int)i == app->search_match_idx) {
            cairo_set_source_rgba(cr, 1.0, 0.55, 0.0, 0.55);
        } else {
            cairo_set_source_rgba(cr, 1.0, 0.85, 0.0, 0.45);
        }
        cairo_rectangle(cr, r->x1, r->y1, r->x2 - r->x1, r->y2 - r->y1);
        cairo_fill(cr);
    }
    cairo_restore(cr);
}

static void update_doc_origins(AppState *app) {
    GtkAllocation alloc;
    gtk_widget_get_allocation(app->drawing_area, &alloc);
    double view_w = MAX(1, alloc.width);
    double view_h = MAX(1, alloc.height);
    double sx = app->hadj ? gtk_adjustment_get_value(app->hadj) : 0.0;
    double sy = app->vadj ? gtk_adjustment_get_value(app->vadj) : 0.0;

    app->doc_origin_x = (app->total_w < view_w) ? (view_w - app->total_w) * 0.5 : -sx;
    app->doc_origin_y = (app->total_h < view_h) ? (view_h - app->total_h) * 0.5 : -sy;
}

static void render_page_at(AppState *app, cairo_t *cr, int page_idx) {
    PageLayout *pl = &app->layouts[page_idx];
    double rw, rh;
    get_rotated_page_size(app, page_idx, &rw, &rh);
    double pw = rw * app->zoom;
    double ph = rh * app->zoom;

    cairo_save(cr);
    cairo_translate(cr, pl->x, pl->y);

    cairo_surface_t *surface = render_cache_get(app, page_idx);
    if (!surface) {
        surface = render_and_cache_page(app, page_idx, app->zoom);
    }

    if (surface) {
        cairo_set_source_surface(cr, surface, 0, 0);
        cairo_paint(cr);
    } else {
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_rectangle(cr, 0, 0, pw, ph);
        cairo_fill(cr);
    }

    /* Ночной режим применяем только к самой странице (до выделения и подсветки поиска) */
    if (app->dark_mode) {
        cairo_save(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_DIFFERENCE);
        cairo_set_source_rgb(cr, 0.88, 0.88, 0.88);
        cairo_rectangle(cr, 0, 0, pw, ph);
        cairo_fill(cr);
        cairo_restore(cr);
    }

    cairo_save(cr);
    apply_page_rotation_transform(cr, app->rotation, pw, ph);
    if (app->search_query && app->search_query[0]) {
        draw_search_highlights_for_page(app, cr, page_idx);
    }
    if (app->sel_page == page_idx) {
        app->doc->render_selection_highlight(app->doc, page_idx, cr, app->zoom, &app->sel_rect);
    }
    cairo_restore(cr);

    if (app->dark_mode) {
        cairo_set_source_rgb(cr, 0.28, 0.28, 0.28);
    } else {
        cairo_set_source_rgb(cr, 0.72, 0.72, 0.72);
    }
    cairo_set_line_width(cr, 1.0);
    cairo_rectangle(cr, 0, 0, pw, ph);
    cairo_stroke(cr);

    cairo_restore(cr);
}

gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data) {
    AppState *app = (AppState *)user_data;

    if (app->dark_mode) {
        cairo_set_source_rgb(cr, 0.12, 0.12, 0.12);
        cairo_paint(cr);
    } else {
        GtkAllocation alloc;
        gtk_widget_get_allocation(widget, &alloc);
        GtkStyleContext *style_ctx = gtk_widget_get_style_context(widget);
        gtk_render_background(style_ctx, cr, 0, 0, alloc.width, alloc.height);
    }

    if (!app->doc || app->page_count <= 0 || !app->layouts) return FALSE;

    update_doc_origins(app);

    cairo_save(cr);
    cairo_translate(cr, app->doc_origin_x, app->doc_origin_y);

    if (app->view_mode == VIEW_CONTINUOUS) {
        double clip_x1, clip_y1, clip_x2, clip_y2;
        cairo_clip_extents(cr, &clip_x1, &clip_y1, &clip_x2, &clip_y2);

        int lo = 0, hi = app->page_count - 1, first_vis = app->page_count;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            double rw, rh;
            get_rotated_page_size(app, mid, &rw, &rh);
            double bottom = app->layouts[mid].y + rh * app->zoom;
            if (bottom >= clip_y1) {
                first_vis = mid;
                hi = mid - 1;
            } else {
                lo = mid + 1;
            }
        }

        for (int i = first_vis; i < app->page_count; i++) {
            double top = app->layouts[i].y;
            if (top > clip_y2) break;
            render_page_at(app, cr, i);
        }
    } else {
        render_page_at(app, cr, app->current_page);
        if (app->view_mode == VIEW_FACING && app->current_page + 1 < app->page_count) {
            render_page_at(app, cr, app->current_page + 1);
        }
    }

    cairo_restore(cr);
    return FALSE;
}

void update_page_counter_label(AppState *app) {
    char buf[64];
    if (app->view_mode == VIEW_FACING && app->current_page + 1 < app->page_count) {
        snprintf(buf, sizeof(buf), "-%d / %d", app->current_page + 2, app->page_count);
    } else {
        snprintf(buf, sizeof(buf), "/ %d", app->page_count);
    }
    gtk_label_set_text(GTK_LABEL(app->page_label), buf);
    if (app->page_entry && !gtk_widget_has_focus(app->page_entry)) {
        snprintf(buf, sizeof(buf), "%d", app->current_page + 1);
        gtk_entry_set_text(GTK_ENTRY(app->page_entry), buf);
    }
}

static void recompute_layouts(AppState *app) {
    double total_w = 0.0;
    double total_h = 0.0;
    const double gap = 12.0;

    if (app->view_mode == VIEW_CONTINUOUS) {
        double max_pw = 0.0;
        for (int i = 0; i < app->page_count; i++) {
            double rw, rh;
            get_rotated_page_size(app, i, &rw, &rh);
            double pw = rw * app->zoom;
            if (pw > max_pw) max_pw = pw;
        }
        total_w = max_pw;

        double cur_y = 0.0;
        for (int i = 0; i < app->page_count; i++) {
            double rw, rh;
            get_rotated_page_size(app, i, &rw, &rh);
            double pw = rw * app->zoom;
            double ph = rh * app->zoom;
            app->layouts[i].x = (max_pw - pw) * 0.5;
            app->layouts[i].y = cur_y;
            cur_y += ph + gap;
        }
        total_h = (cur_y > gap) ? (cur_y - gap) : 0.0;
    } else if (app->view_mode == VIEW_FACING) {
        PageLayout *p1 = &app->layouts[app->current_page];
        double rw1, rh1;
        get_rotated_page_size(app, app->current_page, &rw1, &rh1);
        p1->x = 0.0;
        p1->y = 0.0;
        total_w = rw1 * app->zoom;
        total_h = rh1 * app->zoom;

        if (app->current_page + 1 < app->page_count) {
            PageLayout *p2 = &app->layouts[app->current_page + 1];
            double rw2, rh2;
            get_rotated_page_size(app, app->current_page + 1, &rw2, &rh2);
            p2->x = total_w + gap;
            p2->y = 0.0;
            total_w += gap + rw2 * app->zoom;
            if (rh2 * app->zoom > total_h) total_h = rh2 * app->zoom;
        }
    } else {
        PageLayout *p1 = &app->layouts[app->current_page];
        double rw1, rh1;
        get_rotated_page_size(app, app->current_page, &rw1, &rh1);
        p1->x = 0.0;
        p1->y = 0.0;
        total_w = rw1 * app->zoom;
        total_h = rh1 * app->zoom;
    }

    app->total_w = total_w;
    app->total_h = total_h;
}

static gboolean sync_scrollbar_visibility_idle(gpointer user_data) {
    AppState *app = (AppState *)user_data;
    app->scrollbar_vis_idle_id = 0;

    gboolean need_h = FALSE;
    gboolean need_v = FALSE;
    if (app->doc && app->drawing_area) {
        GtkAllocation alloc;
        gtk_widget_get_allocation(app->drawing_area, &alloc);
        if (alloc.width > 50 && alloc.height > 50) {
            need_h = app->total_w > (double)alloc.width + 0.5;
            need_v = app->total_h > (double)alloc.height + 0.5;
        }
    }

    if (app->hscrollbar && gtk_widget_get_visible(app->hscrollbar) != need_h) {
        gtk_widget_set_visible(app->hscrollbar, need_h);
    }
    if (app->vscrollbar && gtk_widget_get_visible(app->vscrollbar) != need_v) {
        gtk_widget_set_visible(app->vscrollbar, need_v);
    }
    return G_SOURCE_REMOVE;
}

static void sync_adjustment(GtkAdjustment *adj, double target_val,
                            double total_size, double view_size,
                            gboolean update_val) {
    if (!adj) return;
    double upper = MAX(total_size, view_size);
    double max_val = MAX(0.0, upper - view_size);
    if (target_val < 0.0) target_val = 0.0;
    if (target_val > max_val) target_val = max_val;

    double page_inc = view_size * 0.9;
    gboolean changed = (fabs(gtk_adjustment_get_lower(adj)) > 0.01 ||
                        fabs(gtk_adjustment_get_upper(adj) - upper) > 0.5 ||
                        fabs(gtk_adjustment_get_step_increment(adj) - 40.0) > 0.1 ||
                        fabs(gtk_adjustment_get_page_increment(adj) - page_inc) > 0.5 ||
                        fabs(gtk_adjustment_get_page_size(adj) - view_size) > 0.5);

    if (changed) {
        g_object_freeze_notify(G_OBJECT(adj));
        if (fabs(gtk_adjustment_get_lower(adj)) > 0.01) {
            gtk_adjustment_set_lower(adj, 0.0);
        }
        gtk_adjustment_set_upper(adj, upper);
        gtk_adjustment_set_step_increment(adj, 40.0);
        gtk_adjustment_set_page_increment(adj, page_inc);
        gtk_adjustment_set_page_size(adj, view_size);
        g_object_thaw_notify(G_OBJECT(adj));
    }

    double cur_val = gtk_adjustment_get_value(adj);
    if (update_val && fabs(cur_val - target_val) > 0.1) {
        gtk_adjustment_set_value(adj, target_val);
    } else if (!update_val && cur_val > max_val) {
        gtk_adjustment_set_value(adj, max_val);
    }
}

static void configure_scrollbars_ex(AppState *app, double target_x, double target_y,
                                    gboolean update_x, gboolean update_y) {
    GtkAllocation alloc;
    gtk_widget_get_allocation(app->drawing_area, &alloc);
    double view_w = MAX(1.0, (double)alloc.width);
    double view_h = MAX(1.0, (double)alloc.height);

    app->ignore_scroll = TRUE;
    sync_adjustment(app->hadj, target_x, app->total_w, view_w, update_x);
    sync_adjustment(app->vadj, target_y, app->total_h, view_h, update_y);
    app->ignore_scroll = FALSE;

    gboolean need_h = (app->doc && alloc.width > 50 && alloc.height > 50)
                      ? (app->total_w > view_w + 0.5) : FALSE;
    gboolean need_v = (app->doc && alloc.width > 50 && alloc.height > 50)
                      ? (app->total_h > view_h + 0.5) : FALSE;

    gboolean vis_mismatch =
        (app->hscrollbar && gtk_widget_get_visible(app->hscrollbar) != need_h) ||
        (app->vscrollbar && gtk_widget_get_visible(app->vscrollbar) != need_v);
    if (vis_mismatch && app->scrollbar_vis_idle_id == 0) {
        app->scrollbar_vis_idle_id = g_idle_add(sync_scrollbar_visibility_idle, app);
    }

    update_doc_origins(app);
}

static void configure_scrollbars(AppState *app, double target_x, double target_y) {
    configure_scrollbars_ex(app, target_x, target_y, TRUE, TRUE);
}

static gboolean vscroll_relayout_idle(gpointer user_data) {
    AppState *app = (AppState *)user_data;
    app->vscroll_relayout_idle_id = 0;
    if (!app->doc || !app->layouts) return G_SOURCE_REMOVE;

    recompute_layouts(app);
    double cur_x = app->hadj ? gtk_adjustment_get_value(app->hadj) : 0.0;
    double cur_y = app->vadj ? gtk_adjustment_get_value(app->vadj) : 0.0;
    configure_scrollbars_ex(app, cur_x, cur_y, FALSE, FALSE);
    gtk_widget_queue_draw(app->drawing_area);
    return G_SOURCE_REMOVE;
}

void doc_view_schedule_relayout(AppState *app) {
    if (!app->doc || !app->layouts) return;
    if (app->vscroll_relayout_idle_id == 0) {
        app->vscroll_relayout_idle_id = g_idle_add(vscroll_relayout_idle, app);
    }
}

void update_view(AppState *app, gboolean scroll_to_current) {
    if (!app->doc || app->page_count <= 0 || !app->layouts) return;

    ensure_page_size(app, app->current_page);
    if (app->view_mode == VIEW_FACING && app->current_page + 1 < app->page_count) {
        ensure_page_size(app, app->current_page + 1);
    }

    GtkAllocation alloc;
    gtk_widget_get_allocation(app->drawing_area, &alloc);
    if (alloc.width <= 50 || alloc.height <= 50) {
        if (scroll_to_current) {
            app->pending_scroll_to_current = TRUE;
        }
    } else {
        app->pending_scroll_to_current = FALSE;
    }

    recalculate_zoom(app);

    if (app->zoom != app->last_zoom) {
        render_cache_clear(app);
        app->last_zoom = app->zoom;
    }

    recompute_layouts(app);

    double target_x = app->hadj ? gtk_adjustment_get_value(app->hadj) : 0.0;
    double target_y = app->vadj ? gtk_adjustment_get_value(app->vadj) : 0.0;
    if (scroll_to_current) {
        target_x = 0.0;
        target_y = (app->view_mode == VIEW_CONTINUOUS) ? app->layouts[app->current_page].y : 0.0;
    }

    configure_scrollbars(app, target_x, target_y);
    update_page_counter_label(app);
    ui_sync_toggles(app);
    schedule_preload(app);

    gtk_widget_queue_draw(app->drawing_area);
}

void on_hscroll_changed(GtkAdjustment *adj, gpointer user_data) {
    (void)adj;
    AppState *app = (AppState *)user_data;
    update_doc_origins(app);
    gtk_widget_queue_draw(app->drawing_area);
}

void on_vscroll_changed(GtkAdjustment *adj, gpointer user_data) {
    AppState *app = (AppState *)user_data;
    update_doc_origins(app);
    gtk_widget_queue_draw(app->drawing_area);

    if (app->ignore_scroll || !app->doc || app->view_mode != VIEW_CONTINUOUS || !app->layouts) return;

    double scroll_y = gtk_adjustment_get_value(adj);
    double page_size = gtk_adjustment_get_page_size(adj);
    double center_y = scroll_y + page_size * 0.35;

    int found = 0;
    double last_rw, last_rh;
    get_rotated_page_size(app, app->page_count - 1, &last_rw, &last_rh);
    double last_bottom = app->layouts[app->page_count - 1].y + last_rh * app->zoom;
    if (center_y >= last_bottom) {
        found = app->page_count - 1;
    } else if (center_y > app->layouts[0].y) {
        int lo = 0, hi = app->page_count - 1;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            double rw, rh;
            get_rotated_page_size(app, mid, &rw, &rh);
            double top = app->layouts[mid].y;
            double bottom = top + rh * app->zoom + 12.0;
            if (center_y < top) {
                hi = mid - 1;
            } else if (center_y > bottom) {
                lo = mid + 1;
            } else {
                found = mid;
                break;
            }
        }
    }

    gboolean size_changed = FALSE;
    int start_idx = MAX(0, found - 1);
    int end_idx = MIN(app->page_count - 1, found + 2);
    for (int i = start_idx; i <= end_idx; i++) {
        if (ensure_page_size(app, i)) {
            size_changed = TRUE;
        }
    }
    if (size_changed) {
        recompute_layouts(app);
        if (app->vscroll_relayout_idle_id == 0) {
            app->vscroll_relayout_idle_id = g_idle_add(vscroll_relayout_idle, app);
        }
    }

    if (found != app->current_page) {
        app->current_page = found;
        update_page_counter_label(app);
        schedule_preload(app);
    }
}

void goto_page(AppState *app, int page_num) {
    if (!app->doc || app->page_count <= 0) return;
    if (page_num < 0) page_num = 0;
    if (page_num >= app->page_count) page_num = app->page_count - 1;

    app->current_page = page_num;
    app->sel_page = -1;
    search_matches_clear(app);
    update_view(app, TRUE);
}

void change_page(AppState *app, int delta) {
    int step = (app->view_mode == VIEW_FACING) ? 2 : 1;
    goto_page(app, app->current_page + delta * step);
}

void rotate_pages(AppState *app, int delta) {
    if (!app->doc) return;
    app->rotation = (app->rotation + delta + 4) % 4;
    render_cache_clear(app);
    update_view(app, app->view_mode == VIEW_CONTINUOUS);
}

void set_manual_zoom(AppState *app, double new_zoom) {
    if (!app->doc) return;
    if (app->view_mode == VIEW_CONTINUOUS && app->drawing_area && app->layouts) {
        GtkAllocation alloc;
        gtk_widget_get_allocation(app->drawing_area, &alloc);
        if (alloc.width > 50 && alloc.height > 50) {
            set_manual_zoom_at(app, new_zoom, alloc.width * 0.5, alloc.height * 0.5);
            return;
        }
    }
    app->zoom_mode = ZOOM_MANUAL;
    app->zoom = new_zoom;
    if (app->zoom < 0.2) app->zoom = 0.2;
    if (app->zoom > 6.0) app->zoom = 6.0;
    update_view(app, FALSE);
}

void set_manual_zoom_at(AppState *app, double new_zoom, double cursor_x, double cursor_y) {
    if (!app->doc || !app->layouts) return;

    if (new_zoom < 0.2) new_zoom = 0.2;
    if (new_zoom > 6.0) new_zoom = 6.0;
    if (new_zoom == app->zoom && app->zoom_mode == ZOOM_MANUAL) return;

    int anchor_page = find_page_at_point(app, cursor_x, cursor_y);
    double old_zoom = app->zoom;
    double rel_x = (cursor_x - app->doc_origin_x - app->layouts[anchor_page].x) / old_zoom;
    double rel_y = (cursor_y - app->doc_origin_y - app->layouts[anchor_page].y) / old_zoom;

    app->zoom_mode = ZOOM_MANUAL;
    app->zoom = new_zoom;
    if (app->zoom != app->last_zoom) {
        render_cache_clear(app);
        app->last_zoom = app->zoom;
    }

    recompute_layouts(app);
    double target_x = app->layouts[anchor_page].x + rel_x * app->zoom - cursor_x;
    double target_y = app->layouts[anchor_page].y + rel_y * app->zoom - cursor_y;
    configure_scrollbars(app, target_x, target_y);
    update_page_counter_label(app);
    ui_sync_toggles(app);
    schedule_preload(app);
    gtk_widget_queue_draw(app->drawing_area);
}

void copy_selected_text(AppState *app) {
    if (!app->doc || app->sel_page < 0) return;

    char *text = app->doc->get_selected_text(app->doc, app->sel_page, &app->sel_rect);
    if (text && strlen(text) > 0) {
        GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
        gtk_clipboard_set_text(cb, text, -1);
    }
    g_free(text);
}

static void on_print_draw_page(GtkPrintOperation *op, GtkPrintContext *context,
                               gint page_nr, gpointer user_data) {
    (void)op;
    AppState *app = (AppState *)user_data;
    if (!app->doc || page_nr < 0 || page_nr >= app->page_count) return;

    cairo_t *cr = gtk_print_context_get_cairo_context(context);
    double print_w = gtk_print_context_get_width(context);
    double print_h = gtk_print_context_get_height(context);

    double pw = 0.0, ph = 0.0;
    app->doc->get_page_size(app->doc, page_nr, &pw, &ph);
    if (pw <= 0 || ph <= 0) return;

    double rw = (app->rotation == 1 || app->rotation == 3) ? ph : pw;
    double rh = (app->rotation == 1 || app->rotation == 3) ? pw : ph;

    double scale = MIN(print_w / rw, print_h / rh);
    double off_x = (print_w - rw * scale) * 0.5;
    double off_y = (print_h - rh * scale) * 0.5;

    cairo_save(cr);
    cairo_translate(cr, off_x, off_y);
    apply_page_rotation_transform(cr, app->rotation, rw * scale, rh * scale);
    cairo_scale(cr, scale, scale);

    if (app->doc->render_page_sync) {
        double dpi_x = gtk_print_context_get_dpi_x(context);
        double target_dpi = (dpi_x > 72.0) ? MIN(dpi_x, 300.0) : 300.0;
        double raster_zoom = target_dpi / 72.0;
        cairo_scale(cr, 1.0 / raster_zoom, 1.0 / raster_zoom);
        app->doc->render_page_sync(app->doc, page_nr, cr, raster_zoom);
    } else {
        app->doc->render_page(app->doc, page_nr, cr, 1.0);
    }
    cairo_restore(cr);
}

void print_document(AppState *app) {
    if (!app->doc) return;

    GtkPrintOperation *op = gtk_print_operation_new();
    gtk_print_operation_set_n_pages(op, app->page_count);
    gtk_print_operation_set_current_page(op, app->current_page);

    g_signal_connect(op, "draw-page", G_CALLBACK(on_print_draw_page), app);
    gtk_print_operation_run(op, GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG,
                            GTK_WINDOW(app->window), NULL);
    g_object_unref(op);
}

static void search_cache_clear(AppState *app) {
    for (int i = 0; i < SEARCH_CACHE_SIZE; i++) {
        if (app->search_cache[i].rects) {
            g_array_free(app->search_cache[i].rects, TRUE);
            app->search_cache[i].rects = NULL;
        }
        app->search_cache[i].page_idx = -1;
    }
}

static void search_matches_clear(AppState *app) {
    if (app->search_matches) {
        g_array_free(app->search_matches, TRUE);
        app->search_matches = NULL;
    }
    app->search_match_page = -1;
    app->search_match_idx = -1;
}

void search_cancel(AppState *app) {
    if (app->search_idle_id > 0) {
        g_source_remove(app->search_idle_id);
        app->search_idle_id = 0;
    }
    search_matches_clear(app);
    search_cache_clear(app);
}

static void scroll_to_match(AppState *app) {
    if (!app->search_matches || app->search_match_idx < 0 ||
        app->search_match_idx >= (int)app->search_matches->len) return;

    DocRect *r = &g_array_index(app->search_matches, DocRect, app->search_match_idx);
    PageLayout *pl = &app->layouts[app->current_page];

    double rx, ry;
    page_unrotated_to_rotated(app, app->current_page, r->x1, r->y1, &rx, &ry);

    double target_y;
    if (app->view_mode == VIEW_CONTINUOUS) {
        target_y = pl->y + ry * app->zoom - 50.0;
    } else {
        target_y = ry * app->zoom - 50.0;
    }

    double max_y = MAX(0.0, app->total_h - gtk_adjustment_get_page_size(app->vadj));
    if (target_y < 0.0) target_y = 0.0;
    if (target_y > max_y) target_y = max_y;

    app->ignore_scroll = TRUE;
    gtk_adjustment_set_value(app->vadj, target_y);
    app->ignore_scroll = FALSE;
    update_doc_origins(app);

    gtk_widget_queue_draw(app->drawing_area);
}

static void update_search_label(AppState *app) {
    if (!app->search_matches) return;
    int total = (int)app->search_matches->len;
    int idx = app->search_match_idx + 1;
    char buf[64];
    snprintf(buf, sizeof(buf), "Стр. %d, совп. %d/%d", app->current_page + 1, idx, total);
    gtk_label_set_text(GTK_LABEL(app->search_label), buf);
}

static gboolean search_step_idle(gpointer user_data) {
    AppState *app = (AppState *)user_data;
    if (!app->doc || !app->search_query || !app->search_query[0] || app->page_count <= 0) {
        app->search_idle_id = 0;
        return G_SOURCE_REMOVE;
    }

    gint64 start_us = g_get_monotonic_time();
    GArray *rects = g_array_new(FALSE, FALSE, sizeof(DocRect));

    while (app->search_scan_step < app->page_count) {
        int idx = (app->search_scan_start + app->search_scan_step * app->search_direction +
                   app->page_count) % app->page_count;
        g_array_set_size(rects, 0);
        int count = app->doc->find_text(app->doc, idx, app->search_query, rects);
        app->search_scan_step++;

        if (count > 0 && rects->len > 0) {
            search_matches_clear(app);
            app->search_matches = rects;
            app->search_match_page = idx;
            app->search_match_idx = (app->search_direction > 0) ? 0 : (int)rects->len - 1;
            app->current_page = idx;
            app->search_idle_id = 0;
            update_view(app, FALSE);
            scroll_to_match(app);
            update_search_label(app);
            return G_SOURCE_REMOVE;
        }

        if (g_get_monotonic_time() - start_us >= 12000) {
            g_array_free(rects, TRUE);
            return G_SOURCE_CONTINUE;
        }
    }

    g_array_free(rects, TRUE);
    app->search_idle_id = 0;
    gtk_label_set_text(GTK_LABEL(app->search_label), "Не найдено");
    return G_SOURCE_REMOVE;
}

static void find_next_internal(AppState *app, int direction, gboolean include_current) {
    if (!app->doc || !app->search_query || strlen(app->search_query) == 0 || app->page_count <= 0) return;

    if (app->search_idle_id > 0) {
        g_source_remove(app->search_idle_id);
        app->search_idle_id = 0;
    }

    if (app->search_matches && app->search_match_page == app->current_page &&
        app->search_matches->len > 0) {
        int new_idx = app->search_match_idx + direction;
        if (new_idx >= 0 && new_idx < (int)app->search_matches->len) {
            app->search_match_idx = new_idx;
            scroll_to_match(app);
            update_search_label(app);
            return;
        }
    }

    app->search_direction = direction;
    app->search_scan_start = include_current
        ? app->current_page
        : (app->current_page + direction + app->page_count) % app->page_count;
    app->search_scan_step = 0;
    gtk_label_set_text(GTK_LABEL(app->search_label), "Поиск...");
    app->search_idle_id = g_idle_add(search_step_idle, app);
}

void find_next(AppState *app, int direction) {
    find_next_internal(app, direction, FALSE);
}

void on_search_changed(GtkSearchEntry *entry, gpointer user_data) {
    AppState *app = (AppState *)user_data;
    g_free(app->search_query);
    app->search_query = g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));

    search_cancel(app);

    if (strlen(app->search_query) > 0) {
        find_next_internal(app, 1, TRUE);
    } else {
        gtk_label_set_text(GTK_LABEL(app->search_label), "");
        gtk_widget_queue_draw(app->drawing_area);
    }
}

static gboolean load_page_sizes_idle(gpointer user_data) {
    AppState *app = (AppState *)user_data;
    if (!app->doc || !app->layouts || app->page_count <= 0) {
        app->size_loader_idle_id = 0;
        return G_SOURCE_REMOVE;
    }

    gint64 start_us = g_get_monotonic_time();
    gboolean any_changed = FALSE;
    double old_cur_y = app->layouts[app->current_page].y;

    while (app->size_load_cursor < app->page_count) {
        if (ensure_page_size(app, app->size_load_cursor)) {
            any_changed = TRUE;
        }
        app->size_load_cursor++;

        if (g_get_monotonic_time() - start_us >= 8000) {
            break;
        }
    }

    if (any_changed) {
        recompute_layouts(app);
        double sx = app->hadj ? gtk_adjustment_get_value(app->hadj) : 0.0;
        double sy = app->vadj ? gtk_adjustment_get_value(app->vadj) : 0.0;
        if (!app->scrollbar_dragging && app->view_mode == VIEW_CONTINUOUS) {
            sy += (app->layouts[app->current_page].y - old_cur_y);
        }
        configure_scrollbars_ex(app, sx, sy, FALSE, !app->scrollbar_dragging);
        gtk_widget_queue_draw(app->drawing_area);
    }

    if (app->size_load_cursor >= app->page_count) {
        app->size_loader_idle_id = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

void load_document(AppState *app, const char *filename) {
    session_save_for_current(app);

    if (app->doc) {
        app->doc->destroy(app->doc);
        app->doc = NULL;
    }
    g_free(app->current_path);
    app->current_path = NULL;
    g_free(app->layouts);
    app->layouts = NULL;
    render_cache_clear(app);
    search_cancel(app);
    app->page_count = 0;
    app->current_page = 0;
    app->rotation = 0;
    app->sel_page = -1;
    app->last_zoom = 0.0;
    app->total_w = 0.0;
    app->total_h = 0.0;
    if (app->preload_idle_id > 0) {
        g_source_remove(app->preload_idle_id);
        app->preload_idle_id = 0;
    }
    if (app->size_loader_idle_id > 0) {
        g_source_remove(app->size_loader_idle_id);
        app->size_loader_idle_id = 0;
    }
    if (app->scrollbar_vis_idle_id > 0) {
        g_source_remove(app->scrollbar_vis_idle_id);
        app->scrollbar_vis_idle_id = 0;
    }
    if (app->vscroll_relayout_idle_id > 0) {
        g_source_remove(app->vscroll_relayout_idle_id);
        app->vscroll_relayout_idle_id = 0;
    }
    if (app->size_alloc_idle_id > 0) {
        g_source_remove(app->size_alloc_idle_id);
        app->size_alloc_idle_id = 0;
    }
    app->scrollbar_dragging = FALSE;
    app->pending_scroll_to_current = FALSE;
    app->size_load_cursor = 0;

    GError *err = NULL;
    app->doc = doc_open(filename, app->drawing_area, &err);
    if (!app->doc) {
        char *msg = err ? err->message : "Неизвестная ошибка";
        fprintf(stderr, "Не удалось открыть файл %s: %s\n", filename, msg);

        gtk_window_set_title(GTK_WINDOW(app->window), "FeatherPDF");
        gtk_label_set_text(GTK_LABEL(app->page_label), "/ 0");
        gtk_entry_set_text(GTK_ENTRY(app->page_entry), "");
        gtk_label_set_text(GTK_LABEL(app->search_label), "");
        build_toc(app);
        configure_scrollbars(app, 0.0, 0.0);
        ui_refresh_welcome(app);
        gtk_stack_set_visible_child_name(GTK_STACK(app->view_stack), "welcome");
        gtk_widget_queue_draw(app->drawing_area);

        GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(app->window),
                                                   GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                                   GTK_MESSAGE_ERROR,
                                                   GTK_BUTTONS_OK,
                                                   "Не удалось открыть документ");
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", msg);
        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);

        if (err) g_error_free(err);
        return;
    }

    app->current_path = g_strdup(filename);
    app->page_count = app->doc->get_page_count(app->doc);
    app->current_page = 0;
    app->sel_page = -1;

    /* Добавляем в список недавних файлов */
    {
        gchar *uri = g_filename_to_uri(filename, NULL, NULL);
        if (uri) {
            gchar *display_name = g_path_get_basename(filename);
            gchar *groups[] = { (gchar *)"featherpdf", NULL };
            GtkRecentData recent_data = {
                .display_name = display_name,
                .description = NULL,
                .mime_type = NULL,
                .app_name = (gchar *)"FeatherPDF",
                .app_exec = (gchar *)"featherpdf %u",
                .groups = groups,
                .is_private = FALSE
            };
            gtk_recent_manager_add_full(app->recent_manager, uri, &recent_data);
            g_free(display_name);
            g_free(uri);
        }
    }

    if (app->page_count > 0) {
        app->layouts = g_new0(PageLayout, app->page_count);
        ensure_page_size(app, 0);
        double est_w = app->layouts[0].w;
        double est_h = app->layouts[0].h;
        for (int i = 1; i < app->page_count; i++) {
            app->layouts[i].w = est_w;
            app->layouts[i].h = est_h;
        }
    }

    session_restore(app, filename);

    if (app->page_count > 1) {
        app->size_load_cursor = 1;
        app->size_loader_idle_id = g_idle_add(load_page_sizes_idle, app);
    }

    char *basename = g_path_get_basename(filename);
    char *title = g_strdup_printf("%s - FeatherPDF", basename);
    gtk_window_set_title(GTK_WINDOW(app->window), title);
    g_free(title);
    g_free(basename);

    if (g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(app->view_stack)), "viewer") != 0) {
        app->last_alloc_w = 0;
        app->last_alloc_h = 0;
    }
    gtk_stack_set_visible_child_name(GTK_STACK(app->view_stack), "viewer");
    build_toc(app);
    update_view(app, TRUE);
}
