#ifndef APP_H
#define APP_H

#include <gtk/gtk.h>
#include "doc.h"

enum {
    TOC_COL_TITLE = 0,
    TOC_COL_PAGE,
    TOC_NUM_COLS
};

typedef enum {
    VIEW_SINGLE = 0,
    VIEW_CONTINUOUS,
    VIEW_FACING
} ViewMode;

typedef enum {
    ZOOM_MANUAL = 0,
    ZOOM_FIT_WIDTH,
    ZOOM_FIT_PAGE
} ZoomMode;

typedef struct {
    double x;       /* Смещение в виртуальных координатах документа */
    double y;
    double w;       /* Нормализованный размер (72 DPI) */
    double h;
    gboolean size_known;
} PageLayout;

#define RENDER_CACHE_MAX_SLOTS 32
#define RENDER_CACHE_MAX_BYTES (160u * 1024u * 1024u)
#define SEARCH_CACHE_SIZE 16

typedef struct {
    int page_idx;
    double zoom;
    size_t byte_size;
    cairo_surface_t *surface;
} CachedSurface;

typedef struct {
    int page_idx;
    GArray *rects;
} SearchPageCache;

typedef struct AppState AppState;

struct AppState {
    GtkWidget *window;
    GtkWidget *paned;
    GtkWidget *toc_scrolled;
    GtkWidget *toc_tree;
    GtkTreeStore *toc_store;

    /* Кнопки тулбара */
    GtkWidget *btn_toc;
    GtkWidget *btn_print;
    GtkWidget *btn_single;
    GtkWidget *btn_cont;
    GtkWidget *btn_facing;
    GtkWidget *btn_fit_w;
    GtkWidget *btn_fit_p;
    GtkWidget *btn_search;
    GtkWidget *btn_dark;
    gboolean updating_ui;

    /* Недавние файлы */
    GtkWidget *btn_recent;
    GtkWidget *recent_menu;
    GtkRecentManager *recent_manager;

    /* Панель поиска */
    GtkWidget *search_bar;
    GtkWidget *search_entry;
    GtkWidget *search_label;
    char *search_query;

    /* Стартовый экран и виртуальный вьюпорт */
    GtkWidget *view_stack;
    GtkWidget *recent_list;
    GtkWidget *viewport_grid;
    GtkWidget *drawing_area;
    GtkWidget *hscrollbar;
    GtkWidget *vscrollbar;
    GtkAdjustment *hadj;
    GtkAdjustment *vadj;
    double total_w;
    double total_h;
    double doc_origin_x;
    double doc_origin_y;
    int last_alloc_w;
    int last_alloc_h;

    GtkWidget *page_label;
    GtkWidget *page_entry;

    DocBackend *doc;
    char *current_path;
    int page_count;
    int current_page;
    PageLayout *layouts;

    /* Кэш рендера с ограничением по памяти */
    CachedSurface render_cache[RENDER_CACHE_MAX_SLOTS];
    int render_cache_count;
    size_t render_cache_bytes;

    guint preload_idle_id;
    int preload_step;
    guint size_loader_idle_id;
    int size_load_cursor;

    ViewMode view_mode;
    ZoomMode zoom_mode;
    double zoom;
    double last_zoom;
    int rotation;            /* 0, 1 (90°), 2 (180°), 3 (270°) по часовой */
    gboolean dark_mode;
    gboolean is_fullscreen;
    gboolean ignore_scroll;
    gboolean scrollbar_dragging;
    gboolean pending_scroll_to_current;
    guint scrollbar_vis_idle_id;
    guint vscroll_relayout_idle_id;
    guint size_alloc_idle_id;
    int toc_position;

    /* Поиск (кэшированный + фоновый) */
    GArray *search_matches;   /* DocRect для страницы search_match_page */
    int search_match_page;
    int search_match_idx;
    SearchPageCache search_cache[SEARCH_CACHE_SIZE];
    guint search_idle_id;
    int search_direction;
    int search_scan_start;
    int search_scan_step;

    /* Выделение текста мышью, ссылки и panning */
    gboolean is_selecting;
    gboolean drag_moved;
    int sel_page;
    DocRect sel_rect;
    DocRect prev_sel_rect;

    gboolean is_panning;
    gboolean space_pressed;
    double pan_start_x;
    double pan_start_y;
    double pan_scroll_x;
    double pan_scroll_y;
    GdkCursor *cursor_hand;
    GdkCursor *cursor_grab;
};

/* main.c — жизненный цикл состояния */
void app_state_init(AppState *app);
void app_state_cleanup(AppState *app);

/* ui.c — построение интерфейса, оглавление и открытие файлов */
void build_ui(AppState *app);
void ui_sync_toggles(AppState *app);
void ui_refresh_welcome(AppState *app);
void build_toc(AppState *app);
void on_toc_row_activated(GtkTreeView *tree_view, GtkTreePath *path,
                          GtkTreeViewColumn *column, gpointer user_data);
void on_open_clicked(GtkButton *btn, gpointer user_data);
void on_drag_data_received(GtkWidget *widget, GdkDragContext *context,
                           gint x, gint y, GtkSelectionData *data,
                           guint info, guint time, gpointer user_data);

/* render_cache.c — кэш поверхностей Cairo с ограничением по памяти */
void render_cache_clear(AppState *app);
cairo_surface_t *render_cache_get(AppState *app, int page_idx);
cairo_surface_t *render_and_cache_page(AppState *app, int page_idx, double zoom);
void schedule_preload(AppState *app);

/* session.c — хранение и ротация sessions.ini */
typedef struct {
    char *path;
    int page;
    gint64 ts;
} RecentSessionItem;

void session_load_app_settings(AppState *app);
void session_update_toc_position(AppState *app);
void session_save_for_current(AppState *app);
gboolean session_restore(AppState *app, const char *filename);
GArray *session_get_recent(int max_items);

/* doc_view.c — вьюпорт, рендер, зум, поворот, поиск, печать */
gboolean ensure_page_size(AppState *app, int page_idx);
void apply_page_rotation_transform(cairo_t *cr, int rotation, double rw_px, double rh_px);
void get_rotated_page_size(const AppState *app, int page_idx, double *rw, double *rh);
void page_rotated_to_unrotated(const AppState *app, int page_idx, double rx, double ry, double *ux, double *uy);
void update_view(AppState *app, gboolean scroll_to_current);
void doc_view_schedule_relayout(AppState *app);
void update_page_counter_label(AppState *app);
void goto_page(AppState *app, int page_num);
void change_page(AppState *app, int delta);
void rotate_pages(AppState *app, int delta);
void set_manual_zoom(AppState *app, double new_zoom);
void set_manual_zoom_at(AppState *app, double new_zoom, double cursor_x, double cursor_y);
void load_document(AppState *app, const char *filename);
void copy_selected_text(AppState *app);
void print_document(AppState *app);
void find_next(AppState *app, int direction);
void search_cancel(AppState *app);

gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data);
void on_vscroll_changed(GtkAdjustment *adj, gpointer user_data);
void on_hscroll_changed(GtkAdjustment *adj, gpointer user_data);
gboolean on_vscroll_button_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data);
gboolean on_vscroll_button_release(GtkWidget *widget, GdkEventButton *event, gpointer user_data);
void on_search_changed(GtkSearchEntry *entry, gpointer user_data);

/* callbacks.c — обработчики ввода и кнопок */
int find_page_at_point(AppState *app, double x, double y);
gboolean on_button_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data);
gboolean on_motion_notify(GtkWidget *widget, GdkEventMotion *event, gpointer user_data);
gboolean on_button_release(GtkWidget *widget, GdkEventButton *event, gpointer user_data);
gboolean on_scroll_event(GtkWidget *widget, GdkEventScroll *event, gpointer user_data);
void on_size_allocate(GtkWidget *widget, GdkRectangle *alloc, gpointer user_data);
gboolean on_key_press(GtkWidget *widget, GdkEventKey *event, gpointer user_data);
gboolean on_key_release(GtkWidget *widget, GdkEventKey *event, gpointer user_data);
gboolean on_window_delete(GtkWidget *widget, GdkEvent *event, gpointer user_data);
void on_window_destroy(GtkWidget *widget, gpointer user_data);
gboolean on_window_focus_out(GtkWidget *widget, GdkEventFocus *event, gpointer user_data);
void on_page_entry_activated(GtkEntry *entry, gpointer user_data);
void on_recent_item_activated(GtkRecentChooser *chooser, gpointer user_data);

void on_toc_btn(GtkToggleButton *b, gpointer d);
void on_prev_btn(GtkButton *b, gpointer d);
void on_next_btn(GtkButton *b, gpointer d);
void on_single_btn(GtkToggleButton *b, gpointer d);
void on_cont_btn(GtkToggleButton *b, gpointer d);
void on_facing_btn(GtkToggleButton *b, gpointer d);
void on_fit_w_btn(GtkToggleButton *b, gpointer d);
void on_fit_p_btn(GtkToggleButton *b, gpointer d);
void on_zoom_in_btn(GtkButton *b, gpointer d);
void on_zoom_out_btn(GtkButton *b, gpointer d);
void on_rotate_btn(GtkButton *b, gpointer d);
void on_search_btn(GtkToggleButton *b, gpointer d);
void on_dark_btn(GtkToggleButton *b, gpointer d);
void on_print_btn(GtkButton *b, gpointer d);
void on_search_prev_btn(GtkButton *b, gpointer d);
void on_search_next_btn(GtkButton *b, gpointer d);

#endif
