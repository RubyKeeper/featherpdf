#include "app.h"
#include <stdlib.h>

void app_state_init(AppState *app) {
    app->zoom = 1.3;
    app->zoom_mode = ZOOM_FIT_WIDTH;
    app->view_mode = VIEW_CONTINUOUS;
    app->toc_position = 260;
    app->sel_page = -1;
    app->search_match_page = -1;
    app->search_match_idx = -1;
    app->last_zoom = 0.0;
    for (int i = 0; i < RENDER_CACHE_MAX_SLOTS; i++) {
        app->render_cache[i].page_idx = -1;
    }
    for (int i = 0; i < SEARCH_CACHE_SIZE; i++) {
        app->search_cache[i].page_idx = -1;
    }
}

void app_state_cleanup(AppState *app) {
    if (app->preload_idle_id > 0) {
        g_source_remove(app->preload_idle_id);
    }
    if (app->size_loader_idle_id > 0) {
        g_source_remove(app->size_loader_idle_id);
    }
    if (app->scrollbar_vis_idle_id > 0) {
        g_source_remove(app->scrollbar_vis_idle_id);
    }
    if (app->vscroll_relayout_idle_id > 0) {
        g_source_remove(app->vscroll_relayout_idle_id);
    }
    if (app->size_alloc_idle_id > 0) {
        g_source_remove(app->size_alloc_idle_id);
    }
    render_cache_clear(app);
    search_cancel(app);
    if (app->cursor_hand) g_object_unref(app->cursor_hand);
    if (app->cursor_grab) g_object_unref(app->cursor_grab);
    g_free(app->layouts);
    g_free(app->search_query);
    g_free(app->current_path);
    if (app->doc) app->doc->destroy(app->doc);
}

int main(int argc, char *argv[]) {
    gtk_init(&argc, &argv);

    AppState app = {0};
    app_state_init(&app);
    build_ui(&app);
    session_load_app_settings(&app);

    if (argc > 1) {
        char *uri_path = g_str_has_prefix(argv[1], "file://")
                         ? g_filename_from_uri(argv[1], NULL, NULL)
                         : NULL;
        const char *input = uri_path ? uri_path : argv[1];
        char *abs_path = realpath(input, NULL);
        load_document(&app, abs_path ? abs_path : input);
        free(abs_path);
        g_free(uri_path);
    }

    gtk_main();

    app_state_cleanup(&app);
    return 0;
}
