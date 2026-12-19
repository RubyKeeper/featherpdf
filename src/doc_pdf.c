#include "doc.h"
#include <poppler.h>
#include <stdio.h>
#include <string.h>

#define PDF_PAGE_CACHE_SIZE 8

typedef struct {
    int page_idx;
    PopplerPage *page;
} PdfCacheEntry;

typedef struct {
    DocBackend base;
    PopplerDocument *poppler;
    PdfCacheEntry cache[PDF_PAGE_CACHE_SIZE];
    int links_page;
    GList *links_cache;
} PdfBackend;

/* Возвращает страницу без дополнительного ref (borrowed ref). Кэш владеет ref. */
static PopplerPage *pdf_cache_get_page(PdfBackend *self, int page_idx) {
    if (page_idx < 0) return NULL;

    int found = -1;
    for (int i = 0; i < PDF_PAGE_CACHE_SIZE; i++) {
        if (self->cache[i].page_idx == page_idx && self->cache[i].page) {
            found = i;
            break;
        }
    }

    if (found >= 0) {
        /* Перемещаем найденную страницу в конец (MRU) */
        PdfCacheEntry tmp = self->cache[found];
        for (int i = found; i < PDF_PAGE_CACHE_SIZE - 1; i++) {
            self->cache[i] = self->cache[i + 1];
        }
        self->cache[PDF_PAGE_CACHE_SIZE - 1] = tmp;
        return tmp.page;
    }

    PopplerPage *page = poppler_document_get_page(self->poppler, page_idx);
    if (!page) return NULL;

    /* Вытесняем самую старую запись, если кэш заполнен */
    if (self->cache[0].page) {
        g_object_unref(self->cache[0].page);
    }
    for (int i = 0; i < PDF_PAGE_CACHE_SIZE - 1; i++) {
        self->cache[i] = self->cache[i + 1];
    }
    self->cache[PDF_PAGE_CACHE_SIZE - 1].page_idx = page_idx;
    self->cache[PDF_PAGE_CACHE_SIZE - 1].page = page;
    return page;
}

static void pdf_cache_clear(PdfBackend *self) {
    for (int i = 0; i < PDF_PAGE_CACHE_SIZE; i++) {
        if (self->cache[i].page) {
            g_object_unref(self->cache[i].page);
        }
        self->cache[i].page = NULL;
        self->cache[i].page_idx = -1;
    }
}

static int pdf_get_page_count(DocBackend *doc) {
    PdfBackend *self = (PdfBackend *)doc;
    return poppler_document_get_n_pages(self->poppler);
}

static void pdf_get_page_size(DocBackend *doc, int page_idx, double *w, double *h) {
    PdfBackend *self = (PdfBackend *)doc;
    PopplerPage *page = pdf_cache_get_page(self, page_idx);
    if (page) {
        poppler_page_get_size(page, w, h);
    } else {
        *w = 0;
        *h = 0;
    }
}

static gboolean pdf_render_page(DocBackend *doc, int page_idx, cairo_t *cr, double zoom) {
    PdfBackend *self = (PdfBackend *)doc;
    PopplerPage *page = pdf_cache_get_page(self, page_idx);
    if (!page) return FALSE;

    cairo_save(cr);
    cairo_scale(cr, zoom, zoom);
    poppler_page_render(page, cr);
    cairo_restore(cr);
    return TRUE;
}

static void pdf_render_selection_highlight(DocBackend *doc, int page_idx, cairo_t *cr,
                                           double zoom, const DocRect *sel_rect) {
    if (!sel_rect || (sel_rect->x1 == sel_rect->x2 && sel_rect->y1 == sel_rect->y2)) return;

    PdfBackend *self = (PdfBackend *)doc;
    PopplerPage *page = pdf_cache_get_page(self, page_idx);
    if (!page) return;

    PopplerRectangle pr = { sel_rect->x1, sel_rect->y1, sel_rect->x2, sel_rect->y2 };
    PopplerColor glyph_color = { 0xffff, 0xffff, 0xffff };
    PopplerColor bg_color    = { 0x2222, 0x6666, 0xdddd };

    cairo_save(cr);
    cairo_scale(cr, zoom, zoom);
    poppler_page_render_selection(page, cr, &pr, NULL,
                                  POPPLER_SELECTION_GLYPH, &glyph_color, &bg_color);
    cairo_restore(cr);
}

static int pdf_find_text(DocBackend *doc, int page_idx, const char *query, GArray *rects) {
    PdfBackend *self = (PdfBackend *)doc;
    PopplerPage *page = pdf_cache_get_page(self, page_idx);
    if (!page) return 0;

    double pw, ph;
    poppler_page_get_size(page, &pw, &ph);

    GList *matches = poppler_page_find_text(page, query);
    int count = g_list_length(matches);

    if (rects) {
        for (GList *l = matches; l != NULL; l = l->next) {
            PopplerRectangle *r = (PopplerRectangle *)l->data;
            DocRect dr = { r->x1, ph - r->y2, r->x2, ph - r->y1 };
            g_array_append_val(rects, dr);
        }
    }

    g_list_free_full(matches, (GDestroyNotify)poppler_rectangle_free);
    return count;
}

static char *pdf_get_selected_text(DocBackend *doc, int page_idx, const DocRect *sel_rect) {
    PdfBackend *self = (PdfBackend *)doc;
    PopplerPage *page = pdf_cache_get_page(self, page_idx);
    if (!page) return NULL;

    PopplerRectangle pr = { sel_rect->x1, sel_rect->y1, sel_rect->x2, sel_rect->y2 };
    char *text = poppler_page_get_selected_text(page, POPPLER_SELECTION_GLYPH, &pr);
    return text;
}

static void populate_toc_recursive(PdfBackend *self, PopplerIndexIter *iter,
                                   GtkTreeStore *store, GtkTreeIter *parent,
                                   int col_title, int col_page) {
    do {
        PopplerAction *action = poppler_index_iter_get_action(iter);
        if (action) {
            const char *title = NULL;
            int target_page = -1;

            if (action->type == POPPLER_ACTION_GOTO_DEST) {
                title = action->goto_dest.title;
                PopplerDest *dest = action->goto_dest.dest;
                if (dest) {
                    if (dest->type == POPPLER_DEST_NAMED && dest->named_dest) {
                        PopplerDest *resolved = poppler_document_find_dest(self->poppler, dest->named_dest);
                        if (resolved) {
                            target_page = resolved->page_num - 1;
                            poppler_dest_free(resolved);
                        }
                    } else {
                        target_page = dest->page_num - 1;
                    }
                }
            } else if (action->any.title) {
                title = action->any.title;
            }

            GtkTreeIter tree_iter;
            gtk_tree_store_append(store, &tree_iter, parent);
            gtk_tree_store_set(store, &tree_iter,
                               col_title, title ? title : "Без названия",
                               col_page, target_page, -1);
            poppler_action_free(action);

            PopplerIndexIter *child = poppler_index_iter_get_child(iter);
            if (child) {
                populate_toc_recursive(self, child, store, &tree_iter, col_title, col_page);
                poppler_index_iter_free(child);
            }
        }
    } while (poppler_index_iter_next(iter));
}

static gboolean pdf_build_toc(DocBackend *doc, GtkTreeStore *store, int col_title, int col_page) {
    PdfBackend *self = (PdfBackend *)doc;
    PopplerIndexIter *iter = poppler_index_iter_new(self->poppler);
    if (!iter) return FALSE;

    populate_toc_recursive(self, iter, store, NULL, col_title, col_page);
    poppler_index_iter_free(iter);
    return TRUE;
}

static gboolean pdf_get_link_at(DocBackend *doc, int page_idx, double x, double y, DocLink *out_link) {
    PdfBackend *self = (PdfBackend *)doc;
    PopplerPage *page = pdf_cache_get_page(self, page_idx);
    if (!page) return FALSE;

    if (self->links_page != page_idx) {
        if (self->links_cache) {
            poppler_page_free_link_mapping(self->links_cache);
            self->links_cache = NULL;
        }
        self->links_cache = poppler_page_get_link_mapping(page);
        self->links_page = page_idx;
    }

    if (!self->links_cache) return FALSE;

    double pw, ph;
    poppler_page_get_size(page, &pw, &ph);

    for (GList *l = self->links_cache; l != NULL; l = l->next) {
        PopplerLinkMapping *m = (PopplerLinkMapping *)l->data;
        double x1 = m->area.x1;
        double x2 = m->area.x2;
        double y1 = ph - m->area.y2;
        double y2 = ph - m->area.y1;

        if (x < x1 || x > x2 || y < y1 || y > y2 || !m->action) continue;

        if (m->action->type == POPPLER_ACTION_GOTO_DEST) {
            PopplerDest *dest = m->action->goto_dest.dest;
            int target_page = -1;
            if (dest) {
                if (dest->type == POPPLER_DEST_NAMED && dest->named_dest) {
                    PopplerDest *resolved = poppler_document_find_dest(self->poppler, dest->named_dest);
                    if (resolved) {
                        target_page = resolved->page_num - 1;
                        poppler_dest_free(resolved);
                    }
                } else {
                    target_page = dest->page_num - 1;
                }
            }
            if (target_page >= 0) {
                if (out_link) {
                    out_link->type = DOC_LINK_PAGE;
                    out_link->target_page = target_page;
                    out_link->uri = NULL;
                }
                return TRUE;
            }
        } else if (m->action->type == POPPLER_ACTION_URI &&
                   m->action->uri.uri && m->action->uri.uri[0]) {
            if (out_link) {
                out_link->type = DOC_LINK_URI;
                out_link->target_page = -1;
                out_link->uri = g_strdup(m->action->uri.uri);
            }
            return TRUE;
        }
    }

    return FALSE;
}

static void pdf_destroy(DocBackend *doc) {
    PdfBackend *self = (PdfBackend *)doc;
    if (self->links_cache) {
        poppler_page_free_link_mapping(self->links_cache);
        self->links_cache = NULL;
    }
    pdf_cache_clear(self);
    if (self->poppler) g_object_unref(self->poppler);
    g_free(self);
}

DocBackend *doc_pdf_open(const char *filename, GError **error) {
    GError *err = NULL;
    char *uri = g_filename_to_uri(filename, NULL, &err);
    if (!uri) {
        if (err) {
            if (error) *error = g_error_copy(err);
            g_error_free(err);
        } else if (error) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Не удалось преобразовать путь в URI");
        }
        return NULL;
    }

    PopplerDocument *poppler = poppler_document_new_from_file(uri, NULL, &err);
    g_free(uri);

    if (!poppler) {
        if (err) {
            if (error) *error = g_error_copy(err);
            g_error_free(err);
        } else if (error) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Не удалось открыть PDF");
        }
        return NULL;
    }

    PdfBackend *self = g_new0(PdfBackend, 1);
    self->poppler = poppler;
    self->links_page = -1;
    for (int i = 0; i < PDF_PAGE_CACHE_SIZE; i++) {
        self->cache[i].page_idx = -1;
    }

    self->base.get_page_count              = pdf_get_page_count;
    self->base.get_page_size               = pdf_get_page_size;
    self->base.render_page                 = pdf_render_page;
    self->base.find_text                   = pdf_find_text;
    self->base.get_selected_text           = pdf_get_selected_text;
    self->base.render_selection_highlight  = pdf_render_selection_highlight;
    self->base.build_toc                   = pdf_build_toc;
    self->base.get_link_at                 = pdf_get_link_at;
    self->base.destroy                     = pdf_destroy;

    return &self->base;
}
