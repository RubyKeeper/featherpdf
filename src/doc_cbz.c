#include "doc.h"
#include <archive.h>
#include <archive_entry.h>
#include <dlfcn.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CBZ_MAX_CACHED_PAGES 4

typedef struct {
    gboolean loaded;
    void *handle;

    struct archive *(*read_new)(void);
    int (*read_support_format_all)(struct archive *);
    int (*read_support_filter_all)(struct archive *);
    int (*read_open_filename)(struct archive *, const char *, size_t);
    int (*read_next_header)(struct archive *, struct archive_entry **);
    la_ssize_t (*read_data)(struct archive *, void *, size_t);
    int (*read_data_skip)(struct archive *);
    int (*read_free)(struct archive *);
    const char *(*error_string)(struct archive *);
    const char *(*entry_pathname)(struct archive_entry *);
    __LA_MODE_T (*entry_filetype)(struct archive_entry *);
} ArchiveApi;

static ArchiveApi archive_api = {0};

static gboolean cbz_load_api(GError **error) {
    if (archive_api.loaded) return TRUE;

    static const char * const names[] = {
        "libarchive.so.13",
        "libarchive.so",
        NULL
    };
    void *h = doc_dlopen_library(names);
    if (!h) {
        if (error) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "Не найдена библиотека libarchive (установите пакет libarchive13)");
        }
        return FALSE;
    }

    struct {
        void *dst;
        const char *sym;
    } syms[] = {
        { &archive_api.read_new,                "archive_read_new" },
        { &archive_api.read_support_format_all, "archive_read_support_format_all" },
        { &archive_api.read_support_filter_all, "archive_read_support_filter_all" },
        { &archive_api.read_open_filename,      "archive_read_open_filename" },
        { &archive_api.read_next_header,        "archive_read_next_header" },
        { &archive_api.read_data,               "archive_read_data" },
        { &archive_api.read_data_skip,          "archive_read_data_skip" },
        { &archive_api.read_free,               "archive_read_free" },
        { &archive_api.error_string,            "archive_error_string" },
        { &archive_api.entry_pathname,          "archive_entry_pathname" },
        { &archive_api.entry_filetype,          "archive_entry_filetype" }
    };

    for (size_t i = 0; i < G_N_ELEMENTS(syms); i++) {
        void *fn = dlsym(h, syms[i].sym);
        if (!fn) {
            if (error) {
                g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Не найден символ %s в libarchive", syms[i].sym);
            }
            dlclose(h);
            memset(&archive_api, 0, sizeof(archive_api));
            return FALSE;
        }
        memcpy(syms[i].dst, &fn, sizeof(fn));
    }

    archive_api.handle = h;
    archive_api.loaded = TRUE;
    return TRUE;
}

typedef struct {
    char *name;
    char *sort_key;
    size_t entry_seq;
    int width;
    int height;
    gboolean size_known;
} CbzPage;

typedef struct {
    DocBackend base;
    char *archive_path;
    CbzPage *pages;
    int page_count;

    struct archive *stream_a;
    size_t next_entry_seq;

    int cache_cursor;
    int cached_indices[CBZ_MAX_CACHED_PAGES];
    GdkPixbuf *cached_pixbufs[CBZ_MAX_CACHED_PAGES];
} CbzBackend;

typedef struct {
    int width;
    int height;
    gboolean known;
} CbzSizeProbe;

static void on_pixbuf_size_prepared(GdkPixbufLoader *loader, gint width, gint height, gpointer user_data) {
    (void)loader;
    CbzSizeProbe *probe = (CbzSizeProbe *)user_data;
    probe->width = width;
    probe->height = height;
    probe->known = TRUE;
}

static gboolean is_image_filename(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return FALSE;
    return (g_ascii_strcasecmp(dot, ".jpg") == 0 ||
            g_ascii_strcasecmp(dot, ".jpeg") == 0 ||
            g_ascii_strcasecmp(dot, ".png") == 0 ||
            g_ascii_strcasecmp(dot, ".gif") == 0 ||
            g_ascii_strcasecmp(dot, ".bmp") == 0 ||
            g_ascii_strcasecmp(dot, ".webp") == 0);
}

static int cbz_page_count(DocBackend *doc) {
    CbzBackend *self = (CbzBackend *)doc;
    return self->page_count;
}

static void cbz_stream_close(CbzBackend *self) {
    if (self->stream_a) {
        archive_api.read_free(self->stream_a);
        self->stream_a = NULL;
    }
    self->next_entry_seq = 0;
}

static gboolean cbz_load_page_data(CbzBackend *self, int page_idx,
                                   guchar **out_buf, size_t *out_size) {
    if (page_idx < 0 || page_idx >= self->page_count) return FALSE;
    const char *target = self->pages[page_idx].name;
    size_t target_seq = self->pages[page_idx].entry_seq;

    if (!self->stream_a || target_seq < self->next_entry_seq) {
        cbz_stream_close(self);
        self->stream_a = archive_api.read_new();
        archive_api.read_support_format_all(self->stream_a);
        archive_api.read_support_filter_all(self->stream_a);
        if (archive_api.read_open_filename(self->stream_a, self->archive_path, 10240) != ARCHIVE_OK) {
            cbz_stream_close(self);
            return FALSE;
        }
        self->next_entry_seq = 0;
    }

    gboolean found = FALSE;
    struct archive_entry *entry;
    while (archive_api.read_next_header(self->stream_a, &entry) == ARCHIVE_OK) {
        size_t cur_seq = self->next_entry_seq++;
        const char *name = archive_api.entry_pathname(entry);
        if (cur_seq == target_seq && name && strcmp(name, target) == 0) {
            GByteArray *arr = g_byte_array_new();
            guint8 buf[65536];
            ssize_t r;
            gboolean read_err = FALSE;
            while ((r = archive_api.read_data(self->stream_a, buf, sizeof(buf))) > 0) {
                if (arr->len + (size_t)r > 256u * 1024u * 1024u) {
                    read_err = TRUE;
                    break;
                }
                g_byte_array_append(arr, buf, (guint)r);
            }
            if (r < 0 || read_err || arr->len == 0) {
                g_byte_array_free(arr, TRUE);
                cbz_stream_close(self);
            } else {
                *out_size = arr->len;
                *out_buf = g_byte_array_free(arr, FALSE);
                found = TRUE;
            }
            return found;
        }
        archive_api.read_data_skip(self->stream_a);
    }

    cbz_stream_close(self);
    return FALSE;
}

static void cbz_get_page_size(DocBackend *doc, int page_idx, double *w, double *h) {
    CbzBackend *self = (CbzBackend *)doc;
    if (page_idx < 0 || page_idx >= self->page_count) {
        *w = 0; *h = 0; return;
    }
    CbzPage *page = &self->pages[page_idx];
    if (!page->size_known) {
        guchar *buf = NULL;
        size_t size = 0;
        if (cbz_load_page_data(self, page_idx, &buf, &size)) {
            GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
            if (gdk_pixbuf_loader_write(loader, buf, size, NULL)) {
                GdkPixbuf *pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
                if (pixbuf) {
                    page->width = gdk_pixbuf_get_width(pixbuf);
                    page->height = gdk_pixbuf_get_height(pixbuf);
                    page->size_known = TRUE;
                }
            }
            gdk_pixbuf_loader_close(loader, NULL);
            g_object_unref(loader);
            g_free(buf);
        }
        if (!page->size_known) {
            page->width = 800;
            page->height = 1200;
            page->size_known = TRUE;
        }
    }
    *w = page->width;
    *h = page->height;
}

static GdkPixbuf *cbz_load_pixbuf(CbzBackend *self, int page_idx) {
    if (page_idx < 0 || page_idx >= self->page_count) return NULL;

    for (int i = 0; i < CBZ_MAX_CACHED_PAGES; i++) {
        if (self->cached_indices[i] == page_idx && self->cached_pixbufs[i]) {
            return self->cached_pixbufs[i];
        }
    }

    guchar *buf = NULL;
    size_t size = 0;
    if (!cbz_load_page_data(self, page_idx, &buf, &size)) return NULL;

    GdkPixbuf *pixbuf = NULL;
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    gboolean write_ok = gdk_pixbuf_loader_write(loader, buf, size, NULL);
    gboolean close_ok = gdk_pixbuf_loader_close(loader, NULL);
    if (write_ok && close_ok) {
        GdkPixbuf *pb = gdk_pixbuf_loader_get_pixbuf(loader);
        if (pb) pixbuf = g_object_ref(pb);
    }
    g_object_unref(loader);
    g_free(buf);

    if (!pixbuf) return NULL;

    /* Сохраняем в кэш, вытесняя старую запись */
    int old = self->cached_indices[self->cache_cursor];
    if (old >= 0 && old < self->page_count && self->cached_pixbufs[self->cache_cursor]) {
        g_object_unref(self->cached_pixbufs[self->cache_cursor]);
    }
    self->cached_indices[self->cache_cursor] = page_idx;
    self->cached_pixbufs[self->cache_cursor] = pixbuf;
    self->cache_cursor = (self->cache_cursor + 1) % CBZ_MAX_CACHED_PAGES;

    return pixbuf;
}

static gboolean cbz_render_page(DocBackend *doc, int page_idx, cairo_t *cr, double zoom) {
    CbzBackend *self = (CbzBackend *)doc;
    GdkPixbuf *pixbuf = cbz_load_pixbuf(self, page_idx);
    if (!pixbuf) return FALSE;

    cairo_save(cr);
    cairo_scale(cr, zoom, zoom);
    gdk_cairo_set_source_pixbuf(cr, pixbuf, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    return TRUE;
}

static int cbz_find_text(DocBackend *doc, int page_idx, const char *query, GArray *rects) {
    (void)doc; (void)page_idx; (void)query; (void)rects;
    return 0;
}

static char *cbz_get_selected_text(DocBackend *doc, int page_idx, const DocRect *sel_rect) {
    (void)doc; (void)page_idx; (void)sel_rect;
    return NULL;
}

static void cbz_render_selection_highlight(DocBackend *doc, int page_idx, cairo_t *cr,
                                           double zoom, const DocRect *sel_rect) {
    (void)doc; (void)page_idx; (void)cr; (void)zoom; (void)sel_rect;
}

static gboolean cbz_build_toc(DocBackend *doc, GtkTreeStore *store, int col_title, int col_page) {
    (void)doc; (void)store; (void)col_title; (void)col_page;
    return FALSE;
}

static void cbz_destroy(DocBackend *doc) {
    CbzBackend *self = (CbzBackend *)doc;
    cbz_stream_close(self);
    for (int i = 0; i < self->page_count; i++) {
        g_free(self->pages[i].name);
    }
    g_free(self->pages);
    for (int i = 0; i < CBZ_MAX_CACHED_PAGES; i++) {
        if (self->cached_pixbufs[i]) g_object_unref(self->cached_pixbufs[i]);
    }
    g_free(self->archive_path);
    g_free(self);
}

static int cbz_page_compare(const void *a, const void *b) {
    const CbzPage *pa = (const CbzPage *)a;
    const CbzPage *pb = (const CbzPage *)b;
    return strcmp(pa->sort_key, pb->sort_key);
}

DocBackend *doc_cbz_open(const char *filename, GError **error) {
    if (!cbz_load_api(error)) {
        return NULL;
    }

    struct archive *a = archive_api.read_new();
    archive_api.read_support_format_all(a);
    archive_api.read_support_filter_all(a);
    if (archive_api.read_open_filename(a, filename, 10240) != ARCHIVE_OK) {
        if (error) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "Не удалось открыть архив: %s", archive_api.error_string(a));
        }
        archive_api.read_free(a);
        return NULL;
    }

    GArray *pages = g_array_new(FALSE, FALSE, sizeof(CbzPage));
    struct archive_entry *entry;
    guint8 chunk[4096];
    size_t entry_seq = 0;
    while (archive_api.read_next_header(a, &entry) == ARCHIVE_OK) {
        const char *name = archive_api.entry_pathname(entry);
        __LA_MODE_T ft = archive_api.entry_filetype(entry);
        size_t name_len = name ? strlen(name) : 0;
        if (name_len > 0 && name[name_len - 1] != '/' &&
            (ft == AE_IFREG || ft == 0) && is_image_filename(name)) {
            CbzSizeProbe probe = { 0, 0, FALSE };
            GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
            g_signal_connect(loader, "size-prepared", G_CALLBACK(on_pixbuf_size_prepared), &probe);

            ssize_t r;
            while (!probe.known && (r = archive_api.read_data(a, chunk, sizeof(chunk))) > 0) {
                if (!gdk_pixbuf_loader_write(loader, chunk, (gsize)r, NULL)) {
                    break;
                }
            }
            gdk_pixbuf_loader_close(loader, NULL);
            g_object_unref(loader);

            CbzPage page = {
                .name = g_strdup(name),
                .sort_key = g_utf8_collate_key_for_filename(name, -1),
                .entry_seq = entry_seq,
                .width = probe.width,
                .height = probe.height,
                .size_known = probe.known
            };
            g_array_append_val(pages, page);
        }
        entry_seq++;
        archive_api.read_data_skip(a);
    }
    archive_api.read_free(a);

    if (pages->len == 0) {
        if (error) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "В архиве нет изображений");
        }
        g_array_free(pages, TRUE);
        return NULL;
    }

    qsort(pages->data, pages->len, sizeof(CbzPage), cbz_page_compare);

    CbzBackend *self = g_new0(CbzBackend, 1);
    self->archive_path = g_strdup(filename);
    self->page_count = (int)pages->len;
    self->pages = (CbzPage *)g_array_free(pages, FALSE);
    for (int i = 0; i < self->page_count; i++) {
        g_free(self->pages[i].sort_key);
        self->pages[i].sort_key = NULL;
    }
    for (int i = 0; i < CBZ_MAX_CACHED_PAGES; i++) {
        self->cached_indices[i] = -1;
    }

    self->base.get_page_count              = cbz_page_count;
    self->base.get_page_size               = cbz_get_page_size;
    self->base.render_page                 = cbz_render_page;
    self->base.find_text                   = cbz_find_text;
    self->base.get_selected_text           = cbz_get_selected_text;
    self->base.render_selection_highlight  = cbz_render_selection_highlight;
    self->base.build_toc                   = cbz_build_toc;
    self->base.get_link_at                 = NULL;
    self->base.destroy                     = cbz_destroy;

    return &self->base;
}
