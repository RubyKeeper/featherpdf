#ifndef DOC_H
#define DOC_H

#include <gtk/gtk.h>

typedef struct {
    double x1;
    double y1;
    double x2;
    double y2;
} DocRect;

typedef enum {
    DOC_LINK_NONE = 0,
    DOC_LINK_PAGE,
    DOC_LINK_URI
} DocLinkType;

typedef struct {
    DocLinkType type;
    int target_page;
    char *uri;
} DocLink;

typedef struct DocBackend DocBackend;

struct DocBackend {
    int  (*get_page_count)(DocBackend *doc);
    void (*get_page_size)(DocBackend *doc, int page_idx, double *w, double *h);

    /* Базовый рендер страницы (без поиска/выделения). Возвращает TRUE, если страница готова для кэширования. */
    gboolean (*render_page)(DocBackend *doc, int page_idx, cairo_t *cr, double zoom);
    /* Опциональный синхронный рендер (например, для печати асинхронных бэкендов). */
    gboolean (*render_page_sync)(DocBackend *doc, int page_idx, cairo_t *cr, double zoom);

    /* Поиск: возвращает количество совпадений; если rects != NULL, заполняет GArray из DocRect */
    int  (*find_text)(DocBackend *doc, int page_idx, const char *query, GArray *rects);

    char *(*get_selected_text)(DocBackend *doc, int page_idx, const DocRect *sel_rect);
    void (*render_selection_highlight)(DocBackend *doc, int page_idx, cairo_t *cr, double zoom, const DocRect *sel_rect);

    /* Оглавление и ссылки */
    gboolean (*build_toc)(DocBackend *doc, GtkTreeStore *store, int col_title, int col_page);
    gboolean (*get_link_at)(DocBackend *doc, int page_idx, double x, double y, DocLink *out_link);

    void (*destroy)(DocBackend *doc);
};

/* Фабрика открытия документа по расширению файла */
DocBackend *doc_open(const char *filename, GtkWidget *redraw_widget, GError **error);

/* Каталог исполняемого файла и загрузка опциональных .so библиотек */
const char *doc_get_exe_dir(void);
void *doc_dlopen_library(const char *const *names);

/* Внутренние конструкторы бэкендов */
DocBackend *doc_pdf_open(const char *filename, GError **error);
DocBackend *doc_djvu_open(const char *filename, GtkWidget *redraw_widget, GError **error);
DocBackend *doc_cbz_open(const char *filename, GError **error);

#endif
