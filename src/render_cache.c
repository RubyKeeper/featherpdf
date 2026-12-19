#include "app.h"

static void render_cache_evict_slot(AppState *app, int slot) {
    if (slot < 0 || slot >= app->render_cache_count) return;
    if (app->render_cache[slot].surface) {
        cairo_surface_destroy(app->render_cache[slot].surface);
    }
    app->render_cache_bytes -= app->render_cache[slot].byte_size;
    for (int i = slot; i < app->render_cache_count - 1; i++) {
        app->render_cache[i] = app->render_cache[i + 1];
    }
    app->render_cache_count--;
    app->render_cache[app->render_cache_count].page_idx = -1;
    app->render_cache[app->render_cache_count].zoom = 0.0;
    app->render_cache[app->render_cache_count].byte_size = 0;
    app->render_cache[app->render_cache_count].surface = NULL;
}

static void render_cache_move_to_mru(AppState *app, int slot) {
    if (slot < 0 || slot >= app->render_cache_count - 1) return;
    CachedSurface tmp = app->render_cache[slot];
    for (int i = slot; i < app->render_cache_count - 1; i++) {
        app->render_cache[i] = app->render_cache[i + 1];
    }
    app->render_cache[app->render_cache_count - 1] = tmp;
}

cairo_surface_t *render_cache_get(AppState *app, int page_idx) {
    for (int i = 0; i < app->render_cache_count; i++) {
        if (app->render_cache[i].page_idx == page_idx &&
            app->render_cache[i].zoom == app->zoom &&
            app->render_cache[i].surface) {
            render_cache_move_to_mru(app, i);
            return app->render_cache[app->render_cache_count - 1].surface;
        }
    }
    return NULL;
}

static cairo_surface_t *render_cache_put(AppState *app, int page_idx,
                                         cairo_surface_t *surface, size_t byte_size) {
    while (app->render_cache_count >= RENDER_CACHE_MAX_SLOTS ||
           (app->render_cache_count > 0 &&
            app->render_cache_bytes + byte_size > RENDER_CACHE_MAX_BYTES)) {
        render_cache_evict_slot(app, 0);
    }

    int slot = app->render_cache_count++;
    app->render_cache[slot].page_idx = page_idx;
    app->render_cache[slot].zoom = app->zoom;
    app->render_cache[slot].byte_size = byte_size;
    app->render_cache[slot].surface = surface;
    app->render_cache_bytes += byte_size;
    return surface;
}

void render_cache_clear(AppState *app) {
    for (int i = 0; i < app->render_cache_count; i++) {
        if (app->render_cache[i].surface) {
            cairo_surface_destroy(app->render_cache[i].surface);
            app->render_cache[i].surface = NULL;
        }
        app->render_cache[i].page_idx = -1;
        app->render_cache[i].zoom = 0.0;
        app->render_cache[i].byte_size = 0;
    }
    app->render_cache_count = 0;
    app->render_cache_bytes = 0;
}

cairo_surface_t *render_and_cache_page(AppState *app, int page_idx, double zoom) {
    if (!app->doc || !app->layouts) return NULL;
    if (page_idx < 0 || page_idx >= app->page_count) return NULL;

    if (ensure_page_size(app, page_idx)) {
        doc_view_schedule_relayout(app);
    }
    double rw, rh;
    get_rotated_page_size(app, page_idx, &rw, &rh);
    int iw = (int)(rw * zoom + 0.5);
    int ih = (int)(rh * zoom + 0.5);
    if (iw <= 0 || ih <= 0) return NULL;

    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, iw, ih);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return NULL;
    }

    cairo_t *cache_cr = cairo_create(surface);
    cairo_set_source_rgb(cache_cr, 1.0, 1.0, 1.0);
    cairo_paint(cache_cr);
    apply_page_rotation_transform(cache_cr, app->rotation, (double)iw, (double)ih);
    gboolean ready = app->doc->render_page(app->doc, page_idx, cache_cr, zoom);
    cairo_destroy(cache_cr);

    if (!ready) {
        cairo_surface_destroy(surface);
        return NULL;
    }

    size_t byte_size = (size_t)cairo_image_surface_get_stride(surface) * (size_t)ih;
    return render_cache_put(app, page_idx, surface, byte_size);
}

static void render_page_to_cache(AppState *app, int page_idx, double zoom) {
    if (!app->doc || !app->layouts) return;
    if (page_idx < 0 || page_idx >= app->page_count) return;
    if (render_cache_get(app, page_idx)) return;

    render_and_cache_page(app, page_idx, zoom);
}

static gboolean preload_pages_idle(gpointer user_data) {
    static const int offsets[4] = { 1, -1, 2, -2 };
    AppState *app = (AppState *)user_data;
    if (!app->doc || !app->layouts) {
        app->preload_idle_id = 0;
        return G_SOURCE_REMOVE;
    }

    double zoom = app->zoom;
    int cur = app->current_page;

    while (app->preload_step < 4) {
        int idx = cur + offsets[app->preload_step++];
        if (idx < 0 || idx >= app->page_count) continue;
        if (render_cache_get(app, idx)) continue;

        render_page_to_cache(app, idx, zoom);
        if (app->preload_step < 4) {
            return G_SOURCE_CONTINUE;
        }
        break;
    }

    app->preload_idle_id = 0;
    return G_SOURCE_REMOVE;
}

void schedule_preload(AppState *app) {
    if (app->preload_idle_id > 0) {
        g_source_remove(app->preload_idle_id);
    }
    app->preload_step = 0;
    app->preload_idle_id = g_idle_add(preload_pages_idle, app);
}
