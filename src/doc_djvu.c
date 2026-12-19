#include "doc.h"
#include <dlfcn.h>
#include <libdjvu/ddjvuapi.h>
#include <libdjvu/miniexp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DJVU_MAX_CACHED_PAGES 16

typedef struct {
    gboolean loaded;
    void *handle;

    ddjvu_context_t *(*context_create)(const char *);
    void (*context_release)(ddjvu_context_t *);
    ddjvu_document_t *(*document_create_by_filename_utf8)(ddjvu_context_t *, const char *, int);
    ddjvu_job_t *(*document_job)(ddjvu_document_t *);
    ddjvu_status_t (*job_status)(ddjvu_job_t *);
    void (*job_release)(ddjvu_job_t *);
    int (*document_get_pagenum)(ddjvu_document_t *);
    ddjvu_status_t (*document_get_pageinfo)(ddjvu_document_t *, int, ddjvu_pageinfo_t *);
    miniexp_t (*document_get_pagetext)(ddjvu_document_t *, int, const char *);
    miniexp_t (*document_get_outline)(ddjvu_document_t *);
    int (*document_search_pageno)(ddjvu_document_t *, const char *);
    void (*miniexp_release)(ddjvu_document_t *, miniexp_t);
    ddjvu_page_t *(*page_create_by_pageno)(ddjvu_document_t *, int);
    ddjvu_job_t *(*page_job)(ddjvu_page_t *);
    int (*page_render)(ddjvu_page_t *, ddjvu_render_mode_t, const ddjvu_rect_t *,
                       const ddjvu_rect_t *, const ddjvu_format_t *, unsigned long, char *);
    ddjvu_format_t *(*format_create)(ddjvu_format_style_t, int, unsigned int *);
    void (*format_set_row_order)(ddjvu_format_t *, int);
    void (*format_release)(ddjvu_format_t *);
    const ddjvu_message_t *(*message_peek)(ddjvu_context_t *);
    void (*message_pop)(ddjvu_context_t *);
    const ddjvu_message_t *(*message_wait)(ddjvu_context_t *);

    const char *(*miniexp_to_name)(miniexp_t);
    miniexp_t (*miniexp_cddr)(miniexp_t);
    miniexp_t (*miniexp_nth)(int, miniexp_t);
    int (*miniexp_stringp)(miniexp_t);
    const char *(*miniexp_to_str)(miniexp_t);
} DjvuApi;

static DjvuApi djvu_api = {0};

static gboolean djvu_load_api(GError **error) {
    if (djvu_api.loaded) return TRUE;

    static const char * const names[] = {
        "libdjvulibre.so.21",
        "libdjvulibre.so",
        NULL
    };
    void *h = doc_dlopen_library(names);
    if (!h) {
        if (error) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "Не найдена библиотека libdjvulibre (установите пакет libdjvulibre21)");
        }
        return FALSE;
    }

    struct {
        void *dst;
        const char *sym;
    } syms[] = {
        { &djvu_api.context_create,                    "ddjvu_context_create" },
        { &djvu_api.context_release,                   "ddjvu_context_release" },
        { &djvu_api.document_create_by_filename_utf8,  "ddjvu_document_create_by_filename_utf8" },
        { &djvu_api.document_job,                      "ddjvu_document_job" },
        { &djvu_api.job_status,                        "ddjvu_job_status" },
        { &djvu_api.job_release,                       "ddjvu_job_release" },
        { &djvu_api.document_get_pagenum,              "ddjvu_document_get_pagenum" },
        { &djvu_api.document_get_pageinfo,             "ddjvu_document_get_pageinfo" },
        { &djvu_api.document_get_pagetext,             "ddjvu_document_get_pagetext" },
        { &djvu_api.document_get_outline,              "ddjvu_document_get_outline" },
        { &djvu_api.document_search_pageno,            "ddjvu_document_search_pageno" },
        { &djvu_api.miniexp_release,                   "ddjvu_miniexp_release" },
        { &djvu_api.page_create_by_pageno,             "ddjvu_page_create_by_pageno" },
        { &djvu_api.page_job,                          "ddjvu_page_job" },
        { &djvu_api.page_render,                       "ddjvu_page_render" },
        { &djvu_api.format_create,                     "ddjvu_format_create" },
        { &djvu_api.format_set_row_order,              "ddjvu_format_set_row_order" },
        { &djvu_api.format_release,                    "ddjvu_format_release" },
        { &djvu_api.message_peek,                      "ddjvu_message_peek" },
        { &djvu_api.message_pop,                       "ddjvu_message_pop" },
        { &djvu_api.message_wait,                      "ddjvu_message_wait" },
        { &djvu_api.miniexp_to_name,                   "miniexp_to_name" },
        { &djvu_api.miniexp_cddr,                      "miniexp_cddr" },
        { &djvu_api.miniexp_nth,                       "miniexp_nth" },
        { &djvu_api.miniexp_stringp,                   "miniexp_stringp" },
        { &djvu_api.miniexp_to_str,                    "miniexp_to_str" }
    };

    for (size_t i = 0; i < G_N_ELEMENTS(syms); i++) {
        void *fn = dlsym(h, syms[i].sym);
        if (!fn) {
            if (error) {
                g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Не найден символ %s в libdjvulibre", syms[i].sym);
            }
            dlclose(h);
            memset(&djvu_api, 0, sizeof(djvu_api));
            return FALSE;
        }
        memcpy(syms[i].dst, &fn, sizeof(fn));
    }

    djvu_api.handle = h;
    djvu_api.loaded = TRUE;
    return TRUE;
}

typedef struct {
    DocBackend base;
    ddjvu_context_t *ctx;
    ddjvu_document_t *doc;
    ddjvu_format_t *fmt;
    GtkWidget *redraw_widget;
    guint event_timer_id;

    int page_count;
    ddjvu_page_t **pages;       /* Кэш открытых/декодируемых страниц */
    int cached_indices[DJVU_MAX_CACHED_PAGES];
    int cache_cursor;
} DjvuBackend;

/* Обработка асинхронной очереди сообщений DjVuLibre */
static void djvu_process_messages(DjvuBackend *self, gboolean need_redraw) {
    const ddjvu_message_t *msg;
    gboolean dirty = FALSE;

    while ((msg = djvu_api.message_peek(self->ctx))) {
        switch (msg->m_any.tag) {
            case DDJVU_PAGEINFO:
            case DDJVU_REDISPLAY:
            case DDJVU_CHUNK:
                dirty = TRUE;
                break;
            case DDJVU_ERROR:
                fprintf(stderr, "DjVu ошибка: %s\n", msg->m_error.message);
                break;
            default:
                break;
        }
        djvu_api.message_pop(self->ctx);
    }

    if (dirty && need_redraw && self->redraw_widget) {
        gtk_widget_queue_draw(self->redraw_widget);
    }
}

static gboolean on_djvu_poll_timer(gpointer user_data) {
    DjvuBackend *self = (DjvuBackend *)user_data;
    djvu_process_messages(self, TRUE);
    return G_SOURCE_CONTINUE;
}

/* Получение страницы из кэша или запуск её фонового декодирования */
static ddjvu_page_t *djvu_get_or_request_page(DjvuBackend *self, int page_idx) {
    if (page_idx < 0 || page_idx >= self->page_count) return NULL;

    if (self->pages[page_idx]) {
        return self->pages[page_idx];
    }

    /* Вытесняем старую страницу, если кэш заполнен */
    int old_idx = self->cached_indices[self->cache_cursor];
    if (old_idx >= 0 && old_idx < self->page_count && self->pages[old_idx]) {
        djvu_api.job_release(djvu_api.page_job(self->pages[old_idx]));
        self->pages[old_idx] = NULL;
    }

    ddjvu_page_t *page = djvu_api.page_create_by_pageno(self->doc, page_idx);
    self->pages[page_idx] = page;
    self->cached_indices[self->cache_cursor] = page_idx;
    self->cache_cursor = (self->cache_cursor + 1) % DJVU_MAX_CACHED_PAGES;

    return page;
}

static int djvu_get_page_count(DocBackend *doc) {
    DjvuBackend *self = (DjvuBackend *)doc;
    return self->page_count;
}

static ddjvu_status_t djvu_wait_pageinfo(DjvuBackend *self, int page_idx, ddjvu_pageinfo_t *info) {
    ddjvu_status_t status;
    while ((status = djvu_api.document_get_pageinfo(self->doc, page_idx, info)) < DDJVU_JOB_OK) {
        djvu_api.message_wait(self->ctx);
        djvu_process_messages(self, FALSE);
    }
    return status;
}

static void djvu_get_page_size(DocBackend *doc, int page_idx, double *w, double *h) {
    DjvuBackend *self = (DjvuBackend *)doc;
    ddjvu_pageinfo_t info;
    ddjvu_status_t status = djvu_wait_pageinfo(self, page_idx, &info);

    if (status == DDJVU_JOB_OK && info.width > 0 && info.height > 0) {
        double dpi = (info.dpi > 0) ? (double)info.dpi : 300.0;
        /* Нормализуем к 72 DPI, чтобы масштаб совпадал с PDF */
        *w = (double)info.width * 72.0 / dpi;
        *h = (double)info.height * 72.0 / dpi;
    } else {
        *w = 595.0;
        *h = 842.0;
    }
}

/* Рекурсивный обход S-expression текстового слоя DjVu (координаты в DjVu идут снизу вверх) */
static void djvu_scan_words(miniexp_t expr, int page_w_px, int page_h_px,
                            double page_w_pt, double page_h_pt,
                            const char *query_lower, GArray *match_rects,
                            const DocRect *sel_rect, GString *sel_text) {
    if (!miniexp_consp(expr)) return;

    miniexp_t head = miniexp_car(expr);
    if (miniexp_symbolp(head)) {
        const char *tag = djvu_api.miniexp_to_name(head);
        if (strcmp(tag, "word") == 0) {
            miniexp_t args = miniexp_cdr(expr);
            int x1 = miniexp_to_int(djvu_api.miniexp_nth(0, args));
            int y1 = miniexp_to_int(djvu_api.miniexp_nth(1, args));
            int x2 = miniexp_to_int(djvu_api.miniexp_nth(2, args));
            int y2 = miniexp_to_int(djvu_api.miniexp_nth(3, args));
            miniexp_t str_exp = djvu_api.miniexp_nth(4, args);

            if (djvu_api.miniexp_stringp(str_exp) && page_w_px > 0 && page_h_px > 0) {
                const char *word = djvu_api.miniexp_to_str(str_exp);

                /* Переводим в пункты (72 DPI) с осью Y сверху вниз */
                DocRect wr;
                wr.x1 = (double)x1 * page_w_pt / page_w_px;
                wr.x2 = (double)x2 * page_w_pt / page_w_px;
                wr.y1 = (double)(page_h_px - y2) * page_h_pt / page_h_px;
                wr.y2 = (double)(page_h_px - y1) * page_h_pt / page_h_px;

                /* 1. Поиск подстроки */
                if (query_lower && match_rects) {
                    char *word_lower = g_utf8_strdown(word, -1);
                    if (strstr(word_lower, query_lower) != NULL) {
                        g_array_append_val(match_rects, wr);
                    }
                    g_free(word_lower);
                }

                /* 2. Попадание центра слова в прямоугольник выделения */
                if (sel_rect && sel_text) {
                    double sx1 = MIN(sel_rect->x1, sel_rect->x2);
                    double sx2 = MAX(sel_rect->x1, sel_rect->x2);
                    double sy1 = MIN(sel_rect->y1, sel_rect->y2);
                    double sy2 = MAX(sel_rect->y1, sel_rect->y2);

                    double cx = (wr.x1 + wr.x2) * 0.5;
                    double cy = (wr.y1 + wr.y2) * 0.5;

                    if (cx >= sx1 && cx <= sx2 && cy >= sy1 && cy <= sy2) {
                        if (sel_text->len > 0) g_string_append_c(sel_text, ' ');
                        g_string_append(sel_text, word);
                    }
                }
            }
            return;
        }
    }

    for (miniexp_t p = miniexp_cdr(expr); miniexp_consp(p); p = miniexp_cdr(p)) {
        djvu_scan_words(miniexp_car(p), page_w_px, page_h_px,
                        page_w_pt, page_h_pt, query_lower, match_rects, sel_rect, sel_text);
    }
}

static miniexp_t djvu_get_pagetext_sync(DjvuBackend *self, int page_idx) {
    miniexp_t text;
    while ((text = djvu_api.document_get_pagetext(self->doc, page_idx, "word")) == miniexp_dummy) {
        djvu_api.message_wait(self->ctx);
        djvu_process_messages(self, FALSE);
    }
    return text;
}

static gboolean djvu_render_page_internal(DocBackend *doc, int page_idx, cairo_t *cr,
                                          double zoom, gboolean sync) {
    DjvuBackend *self = (DjvuBackend *)doc;
    double pw, ph;
    djvu_get_page_size(doc, page_idx, &pw, &ph);

    int target_w = (int)(pw * zoom + 0.5);
    int target_h = (int)(ph * zoom + 0.5);
    if (target_w <= 0 || target_h <= 0) return FALSE;

    ddjvu_page_t *page = djvu_get_or_request_page(self, page_idx);
    if (!page) return FALSE;

    /* Забираем накопившиеся сообщения перед проверкой статуса */
    djvu_process_messages(self, FALSE);

    ddjvu_status_t status = djvu_api.job_status(djvu_api.page_job(page));
    if (sync) {
        while (status < DDJVU_JOB_OK) {
            djvu_api.message_wait(self->ctx);
            djvu_process_messages(self, FALSE);
            status = djvu_api.job_status(djvu_api.page_job(page));
        }
    } else if (status < DDJVU_JOB_OK) {
        return FALSE;
    }
    if (status >= DDJVU_JOB_FAILED) {
        return TRUE;
    }

    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, target_w, target_h);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return FALSE;
    }

    unsigned char *data = cairo_image_surface_get_data(surface);
    int stride = cairo_image_surface_get_stride(surface);

    ddjvu_rect_t prect = { 0, 0, (unsigned int)target_w, (unsigned int)target_h };
    ddjvu_rect_t rrect = prect;

    cairo_surface_flush(surface);
    if (djvu_api.page_render(page, DDJVU_RENDER_COLOR, &prect, &rrect, self->fmt, stride, (char *)data)) {
        cairo_surface_mark_dirty(surface);
        cairo_set_source_surface(cr, surface, 0, 0);
        cairo_paint(cr);
    }
    cairo_surface_destroy(surface);
    return TRUE;
}

static gboolean djvu_render_page(DocBackend *doc, int page_idx, cairo_t *cr, double zoom) {
    return djvu_render_page_internal(doc, page_idx, cr, zoom, FALSE);
}

static gboolean djvu_render_page_sync(DocBackend *doc, int page_idx, cairo_t *cr, double zoom) {
    return djvu_render_page_internal(doc, page_idx, cr, zoom, TRUE);
}

static void djvu_render_selection_highlight(DocBackend *doc, int page_idx, cairo_t *cr,
                                            double zoom, const DocRect *sel_rect) {
    (void)doc; (void)page_idx;
    if (!sel_rect || (sel_rect->x1 == sel_rect->x2 && sel_rect->y1 == sel_rect->y2)) return;

    double sx1 = MIN(sel_rect->x1, sel_rect->x2);
    double sx2 = MAX(sel_rect->x1, sel_rect->x2);
    double sy1 = MIN(sel_rect->y1, sel_rect->y2);
    double sy2 = MAX(sel_rect->y1, sel_rect->y2);

    cairo_save(cr);
    cairo_scale(cr, zoom, zoom);
    cairo_set_source_rgba(cr, 0.13, 0.40, 0.87, 0.35);
    cairo_rectangle(cr, sx1, sy1, sx2 - sx1, sy2 - sy1);
    cairo_fill(cr);
    cairo_restore(cr);
}

static int djvu_find_text(DocBackend *doc, int page_idx, const char *query, GArray *rects) {
    DjvuBackend *self = (DjvuBackend *)doc;
    ddjvu_pageinfo_t info;
    if (djvu_wait_pageinfo(self, page_idx, &info) != DDJVU_JOB_OK) return 0;

    miniexp_t text = djvu_get_pagetext_sync(self, page_idx);
    if (text == miniexp_nil) return 0;

    double pw, ph;
    djvu_get_page_size(doc, page_idx, &pw, &ph);

    GArray *tmp = rects ? rects : g_array_new(FALSE, FALSE, sizeof(DocRect));
    char *q_lower = g_utf8_strdown(query, -1);
    djvu_scan_words(text, info.width, info.height, pw, ph, q_lower, tmp, NULL, NULL);
    g_free(q_lower);

    int count = (int)tmp->len;
    if (!rects) g_array_free(tmp, TRUE);

    djvu_api.miniexp_release(self->doc, text);
    return count;
}

static char *djvu_get_selected_text(DocBackend *doc, int page_idx, const DocRect *sel_rect) {
    DjvuBackend *self = (DjvuBackend *)doc;
    ddjvu_pageinfo_t info;
    if (djvu_wait_pageinfo(self, page_idx, &info) != DDJVU_JOB_OK) return NULL;

    miniexp_t text = djvu_get_pagetext_sync(self, page_idx);
    if (text == miniexp_nil) return NULL;

    double pw, ph;
    djvu_get_page_size(doc, page_idx, &pw, &ph);

    GString *res = g_string_new("");
    djvu_scan_words(text, info.width, info.height, pw, ph, NULL, NULL, sel_rect, res);
    djvu_api.miniexp_release(self->doc, text);

    return g_string_free(res, FALSE);
}

static void djvu_populate_toc_recursive(DjvuBackend *self, miniexp_t list,
                                        GtkTreeStore *store, GtkTreeIter *parent,
                                        int col_title, int col_page) {
    for (miniexp_t p = list; miniexp_consp(p); p = miniexp_cdr(p)) {
        miniexp_t item = miniexp_car(p);
        if (!miniexp_consp(item)) continue;

        miniexp_t title_exp = djvu_api.miniexp_nth(0, item);
        miniexp_t url_exp   = djvu_api.miniexp_nth(1, item);

        const char *title = djvu_api.miniexp_stringp(title_exp) ? djvu_api.miniexp_to_str(title_exp) : "Без названия";
        int target_page = -1;

        if (djvu_api.miniexp_stringp(url_exp)) {
            const char *url = djvu_api.miniexp_to_str(url_exp);
            if (url[0] == '#') {
                char *endptr = NULL;
                long pnum = strtol(url + 1, &endptr, 10);
                if (endptr != url + 1 && *endptr == '\0') {
                    target_page = (int)pnum - 1;
                } else {
                    target_page = djvu_api.document_search_pageno(self->doc, url + 1);
                }
            }
        }

        GtkTreeIter tree_iter;
        gtk_tree_store_append(store, &tree_iter, parent);
        gtk_tree_store_set(store, &tree_iter,
                           col_title, title,
                           col_page, target_page, -1);

        miniexp_t children = djvu_api.miniexp_cddr(item);
        if (miniexp_consp(children)) {
            djvu_populate_toc_recursive(self, children, store, &tree_iter, col_title, col_page);
        }
    }
}

static gboolean djvu_build_toc(DocBackend *doc, GtkTreeStore *store, int col_title, int col_page) {
    DjvuBackend *self = (DjvuBackend *)doc;
    miniexp_t outline;

    while ((outline = djvu_api.document_get_outline(self->doc)) == miniexp_dummy) {
        djvu_api.message_wait(self->ctx);
        djvu_process_messages(self, FALSE);
    }

    if (outline == miniexp_nil || !miniexp_consp(outline)) return FALSE;

    miniexp_t items = miniexp_cdr(outline);
    if (!miniexp_consp(items)) {
        djvu_api.miniexp_release(self->doc, outline);
        return FALSE;
    }

    djvu_populate_toc_recursive(self, items, store, NULL, col_title, col_page);
    djvu_api.miniexp_release(self->doc, outline);
    return TRUE;
}

static void djvu_destroy(DocBackend *doc) {
    DjvuBackend *self = (DjvuBackend *)doc;
    if (self->event_timer_id > 0) g_source_remove(self->event_timer_id);

    if (self->pages) {
        for (int i = 0; i < self->page_count; i++) {
            if (self->pages[i]) djvu_api.job_release(djvu_api.page_job(self->pages[i]));
        }
        g_free(self->pages);
    }

    if (self->fmt) djvu_api.format_release(self->fmt);
    if (self->doc) djvu_api.job_release(djvu_api.document_job(self->doc));
    if (self->ctx) djvu_api.context_release(self->ctx);
    g_free(self);
}

DocBackend *doc_djvu_open(const char *filename, GtkWidget *redraw_widget, GError **error) {
    if (!djvu_load_api(error)) {
        return NULL;
    }

    ddjvu_context_t *ctx = djvu_api.context_create("featherpdf");
    if (!ctx) {
        if (error) g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Не удалось создать контекст DjVuLibre");
        return NULL;
    }

    ddjvu_document_t *doc = djvu_api.document_create_by_filename_utf8(ctx, filename, TRUE);
    if (!doc) {
        if (error) g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Не удалось открыть DjVu файл");
        djvu_api.context_release(ctx);
        return NULL;
    }

    DjvuBackend *self = g_new0(DjvuBackend, 1);
    self->ctx = ctx;
    self->doc = doc;
    self->redraw_widget = redraw_widget;

    /* Ждём декодирования заголовка документа (количества страниц) */
    while (djvu_api.job_status(djvu_api.document_job(self->doc)) < DDJVU_JOB_OK) {
        djvu_api.message_wait(self->ctx);
        djvu_process_messages(self, FALSE);
    }

    if (djvu_api.job_status(djvu_api.document_job(self->doc)) >= DDJVU_JOB_FAILED) {
        if (error) g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Не удалось декодировать DjVu файл");
        djvu_destroy(&self->base);
        return NULL;
    }

    self->page_count = djvu_api.document_get_pagenum(self->doc);
    self->pages = g_new0(ddjvu_page_t *, self->page_count);
    for (int i = 0; i < DJVU_MAX_CACHED_PAGES; i++) {
        self->cached_indices[i] = -1;
    }

    /* Формат пикселей под Cairo CAIRO_FORMAT_RGB24 (0x00RRGGBB в native endian, сверху вниз) */
    unsigned int masks[4] = { 0x00ff0000, 0x0000ff00, 0x000000ff, 0x00000000 };
    self->fmt = djvu_api.format_create(DDJVU_FORMAT_RGBMASK32, 4, masks);
    djvu_api.format_set_row_order(self->fmt, 1);

    /* Опрос очереди сообщений для фоновой отрисовки страниц */
    self->event_timer_id = g_timeout_add(30, on_djvu_poll_timer, self);

    self->base.get_page_count              = djvu_get_page_count;
    self->base.get_page_size               = djvu_get_page_size;
    self->base.render_page                 = djvu_render_page;
    self->base.render_page_sync            = djvu_render_page_sync;
    self->base.find_text                   = djvu_find_text;
    self->base.get_selected_text           = djvu_get_selected_text;
    self->base.render_selection_highlight  = djvu_render_selection_highlight;
    self->base.build_toc                   = djvu_build_toc;
    self->base.get_link_at                 = NULL;
    self->base.destroy                     = djvu_destroy;

    return &self->base;
}
