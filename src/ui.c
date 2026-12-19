#include "app.h"
#include <stdio.h>
#include <string.h>

void build_toc(AppState *app) {
    gtk_tree_store_clear(app->toc_store);
    if (!app->doc) {
        session_update_toc_position(app);
        gtk_widget_hide(app->toc_scrolled);
        ui_sync_toggles(app);
        return;
    }

    if (app->doc->build_toc(app->doc, app->toc_store, TOC_COL_TITLE, TOC_COL_PAGE)) {
        gtk_tree_view_expand_all(GTK_TREE_VIEW(app->toc_tree));
        gtk_paned_set_position(GTK_PANED(app->paned), app->toc_position);
        gtk_widget_show(app->toc_scrolled);
    } else {
        session_update_toc_position(app);
        gtk_widget_hide(app->toc_scrolled);
    }
    ui_sync_toggles(app);
}

void on_toc_row_activated(GtkTreeView *tree_view, GtkTreePath *path,
                          GtkTreeViewColumn *column, gpointer user_data) {
    (void)column;
    AppState *app = (AppState *)user_data;
    GtkTreeModel *model = gtk_tree_view_get_model(tree_view);
    GtkTreeIter iter;

    if (gtk_tree_model_get_iter(model, &iter, path)) {
        int target_page = -1;
        gtk_tree_model_get(model, &iter, TOC_COL_PAGE, &target_page, -1);
        if (target_page >= 0) goto_page(app, target_page);
    }
}

static void add_filter_patterns(GtkFileFilter *filter, const char * const *patterns) {
    for (size_t i = 0; patterns[i] != NULL; i++) {
        gtk_file_filter_add_pattern(filter, patterns[i]);
    }
}

void on_open_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    AppState *app = (AppState *)user_data;
    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Открыть документ", GTK_WINDOW(app->window), GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Отмена", GTK_RESPONSE_CANCEL, "_Открыть", GTK_RESPONSE_ACCEPT, NULL);

    static const char * const pdf_patterns[]  = { "*.pdf", "*.PDF", NULL };
    static const char * const djvu_patterns[] = { "*.djvu", "*.DJVU", "*.djv", NULL };
    static const char * const cbz_patterns[]  = { "*.cbz", "*.CBZ", "*.cbr", "*.CBR",
                                                  "*.zip", "*.ZIP", "*.rar", "*.RAR", NULL };

    GtkFileFilter *filter_all = gtk_file_filter_new();
    gtk_file_filter_set_name(filter_all, "Все поддерживаемые (PDF, DjVu, CBZ/CBR)");
    add_filter_patterns(filter_all, pdf_patterns);
    add_filter_patterns(filter_all, djvu_patterns);
    add_filter_patterns(filter_all, cbz_patterns);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter_all);

    GtkFileFilter *filter_pdf = gtk_file_filter_new();
    gtk_file_filter_set_name(filter_pdf, "Документы PDF (*.pdf)");
    add_filter_patterns(filter_pdf, pdf_patterns);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter_pdf);

    GtkFileFilter *filter_djvu = gtk_file_filter_new();
    gtk_file_filter_set_name(filter_djvu, "Документы DjVu (*.djvu, *.djv)");
    add_filter_patterns(filter_djvu, djvu_patterns);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter_djvu);

    GtkFileFilter *filter_cbz = gtk_file_filter_new();
    gtk_file_filter_set_name(filter_cbz, "Комиксы (*.cbz, *.cbr, *.zip, *.rar)");
    add_filter_patterns(filter_cbz, cbz_patterns);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter_cbz);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        load_document(app, filename);
        g_free(filename);
    }
    gtk_widget_destroy(dialog);
}

void on_drag_data_received(GtkWidget *widget, GdkDragContext *context,
                           gint x, gint y, GtkSelectionData *data,
                           guint info, guint time, gpointer user_data) {
    (void)widget; (void)x; (void)y; (void)info;
    AppState *app = (AppState *)user_data;
    gboolean success = FALSE;
    gchar **uris = gtk_selection_data_get_uris(data);
    if (uris && uris[0]) {
        char *filename = g_filename_from_uri(uris[0], NULL, NULL);
        if (filename) {
            load_document(app, filename);
            g_free(filename);
            success = TRUE;
        }
        g_strfreev(uris);
    }
    gtk_drag_finish(context, success, FALSE, time);
}

static GtkWidget *make_icon_btn(const char *icon_name, const char *tooltip) {
    GtkWidget *btn = gtk_button_new_from_icon_name(icon_name, GTK_ICON_SIZE_BUTTON);
    if (tooltip) gtk_widget_set_tooltip_text(btn, tooltip);
    return btn;
}

static GtkWidget *make_icon_toggle_btn(const char *icon_name, const char *tooltip) {
    GtkWidget *btn = gtk_toggle_button_new();
    GtkWidget *img = gtk_image_new_from_icon_name(icon_name, GTK_ICON_SIZE_BUTTON);
    gtk_container_add(GTK_CONTAINER(btn), img);
    if (tooltip) gtk_widget_set_tooltip_text(btn, tooltip);
    return btn;
}

static GtkWidget *make_linked_box(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), GTK_STYLE_CLASS_LINKED);
    return box;
}

static GtkWidget *make_vsep(void) {
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_margin_top(sep, 4);
    gtk_widget_set_margin_bottom(sep, 4);
    return sep;
}

void ui_sync_toggles(AppState *app) {
    app->updating_ui = TRUE;

    if (app->btn_toc && app->toc_scrolled) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_toc),
                                     gtk_widget_get_visible(app->toc_scrolled));
    }
    if (app->btn_single) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_single),
                                     app->view_mode == VIEW_SINGLE);
    }
    if (app->btn_cont) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_cont),
                                     app->view_mode == VIEW_CONTINUOUS);
    }
    if (app->btn_facing) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_facing),
                                     app->view_mode == VIEW_FACING);
    }
    if (app->btn_fit_w) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_fit_w),
                                     app->zoom_mode == ZOOM_FIT_WIDTH);
    }
    if (app->btn_fit_p) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_fit_p),
                                     app->zoom_mode == ZOOM_FIT_PAGE);
    }
    if (app->btn_dark) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_dark),
                                     app->dark_mode);
    }
    if (app->btn_search && app->search_bar) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(app->btn_search),
                                     gtk_search_bar_get_search_mode(GTK_SEARCH_BAR(app->search_bar)));
    }

    app->updating_ui = FALSE;
}

static void on_welcome_row_activated(GtkListBox *box, GtkListBoxRow *row, gpointer user_data) {
    (void)box;
    AppState *app = (AppState *)user_data;
    const char *path = (const char *)g_object_get_data(G_OBJECT(row), "doc-path");
    if (path) {
        load_document(app, path);
    }
}

static const char *icon_for_doc_path(const char *path) {
    const char *dot = strrchr(path, '.');
    if (dot && (g_ascii_strcasecmp(dot, ".cbz") == 0 ||
                g_ascii_strcasecmp(dot, ".cbr") == 0 ||
                g_ascii_strcasecmp(dot, ".zip") == 0 ||
                g_ascii_strcasecmp(dot, ".rar") == 0)) {
        return "package-x-generic";
    }
    if (dot && (g_ascii_strcasecmp(dot, ".djvu") == 0 ||
                g_ascii_strcasecmp(dot, ".djv") == 0)) {
        return "x-office-document";
    }
    return "application-pdf";
}

void ui_refresh_welcome(AppState *app) {
    if (!app->recent_list) return;

    GList *children = gtk_container_get_children(GTK_CONTAINER(app->recent_list));
    for (GList *l = children; l != NULL; l = l->next) {
        gtk_widget_destroy(GTK_WIDGET(l->data));
    }
    g_list_free(children);

    GArray *items = session_get_recent(12);
    if (items->len == 0) {
        GtkWidget *row = gtk_list_box_row_new();
        gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
        GtkWidget *lbl = gtk_label_new("Нет недавних документов.\nОткройте PDF, DjVu или CBZ/CBR (Ctrl+O) или перетащите файл сюда.");
        gtk_label_set_justify(GTK_LABEL(lbl), GTK_JUSTIFY_CENTER);
        gtk_widget_set_margin_top(lbl, 32);
        gtk_widget_set_margin_bottom(lbl, 32);
        gtk_widget_set_margin_start(lbl, 24);
        gtk_widget_set_margin_end(lbl, 24);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "dim-label");
        gtk_container_add(GTK_CONTAINER(row), lbl);
        gtk_list_box_insert(GTK_LIST_BOX(app->recent_list), row, -1);
    } else {
        for (guint i = 0; i < items->len; i++) {
            RecentSessionItem *it = &g_array_index(items, RecentSessionItem, i);
            GtkWidget *row = gtk_list_box_row_new();
            g_object_set_data_full(G_OBJECT(row), "doc-path", g_strdup(it->path), g_free);

            GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
            gtk_widget_set_margin_top(hbox, 10);
            gtk_widget_set_margin_bottom(hbox, 10);
            gtk_widget_set_margin_start(hbox, 14);
            gtk_widget_set_margin_end(hbox, 14);

            GtkWidget *icon = gtk_image_new_from_icon_name(icon_for_doc_path(it->path), GTK_ICON_SIZE_DND);
            gtk_box_pack_start(GTK_BOX(hbox), icon, FALSE, FALSE, 0);

            GtkWidget *text_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
            char *base = g_path_get_basename(it->path);
            char *dir = g_path_get_dirname(it->path);

            GtkWidget *lbl_name = gtk_label_new(NULL);
            char *markup = g_markup_printf_escaped("<b>%s</b>", base);
            gtk_label_set_markup(GTK_LABEL(lbl_name), markup);
            gtk_label_set_xalign(GTK_LABEL(lbl_name), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(lbl_name), PANGO_ELLIPSIZE_END);
            g_free(markup);

            GtkWidget *lbl_dir = gtk_label_new(dir);
            gtk_label_set_xalign(GTK_LABEL(lbl_dir), 0.0f);
            gtk_label_set_ellipsize(GTK_LABEL(lbl_dir), PANGO_ELLIPSIZE_START);
            gtk_style_context_add_class(gtk_widget_get_style_context(lbl_dir), "dim-label");

            gtk_box_pack_start(GTK_BOX(text_box), lbl_name, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(text_box), lbl_dir, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(hbox), text_box, TRUE, TRUE, 0);

            char page_buf[32];
            snprintf(page_buf, sizeof(page_buf), "Стр. %d", it->page + 1);
            GtkWidget *lbl_page = gtk_label_new(page_buf);
            gtk_style_context_add_class(gtk_widget_get_style_context(lbl_page), "dim-label");
            gtk_box_pack_end(GTK_BOX(hbox), lbl_page, FALSE, FALSE, 0);

            gtk_container_add(GTK_CONTAINER(row), hbox);
            gtk_list_box_insert(GTK_LIST_BOX(app->recent_list), row, -1);

            g_free(base);
            g_free(dir);
            g_free(it->path);
        }
    }
    g_array_free(items, TRUE);
    gtk_widget_show_all(app->recent_list);
}

void build_ui(AppState *app) {
    app->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(app->window), "FeatherPDF");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 1200, 1000);

    char *icon_path = g_build_filename(doc_get_exe_dir(), "featherpdf.svg", NULL);
    if (!g_file_test(icon_path, G_FILE_TEST_EXISTS) ||
        !gtk_window_set_icon_from_file(GTK_WINDOW(app->window), icon_path, NULL)) {
        gtk_window_set_icon_name(GTK_WINDOW(app->window), "featherpdf");
    }
    g_free(icon_path);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(app->window), vbox);

    /* Тулбар */
    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_top(toolbar, 4);
    gtk_widget_set_margin_bottom(toolbar, 4);
    gtk_widget_set_margin_start(toolbar, 6);
    gtk_widget_set_margin_end(toolbar, 6);
    gtk_box_pack_start(GTK_BOX(vbox), toolbar, FALSE, FALSE, 0);

    app->btn_toc = make_icon_toggle_btn("open-menu-symbolic", "Оглавление (F12)");

    app->recent_manager = gtk_recent_manager_get_default();
    app->recent_menu = gtk_recent_chooser_menu_new();
    gtk_recent_chooser_set_show_icons(GTK_RECENT_CHOOSER(app->recent_menu), FALSE);
    gtk_recent_chooser_set_local_only(GTK_RECENT_CHOOSER(app->recent_menu), TRUE);
    gtk_recent_chooser_set_sort_type(GTK_RECENT_CHOOSER(app->recent_menu), GTK_RECENT_SORT_MRU);
    gtk_recent_chooser_set_limit(GTK_RECENT_CHOOSER(app->recent_menu), 10);

    GtkRecentFilter *filter = gtk_recent_filter_new();
    gtk_recent_filter_set_name(filter, "FeatherPDF");
    gtk_recent_filter_add_group(filter, "featherpdf");
    gtk_recent_chooser_add_filter(GTK_RECENT_CHOOSER(app->recent_menu), filter);

    GtkWidget *file_box = make_linked_box();
    GtkWidget *btn_open = gtk_button_new_with_label("Открыть");
    gtk_button_set_image(GTK_BUTTON(btn_open),
                         gtk_image_new_from_icon_name("document-open-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(btn_open), TRUE);
    gtk_widget_set_tooltip_text(btn_open, "Открыть документ (Ctrl+O)");
    app->btn_recent = gtk_menu_button_new();
    gtk_button_set_image(GTK_BUTTON(app->btn_recent),
                         gtk_image_new_from_icon_name("document-open-recent-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(app->btn_recent, "Недавние документы");
    gtk_menu_button_set_popup(GTK_MENU_BUTTON(app->btn_recent), app->recent_menu);
    app->btn_print = make_icon_btn("document-print-symbolic", "Печать (Ctrl+P)");
    gtk_box_pack_start(GTK_BOX(file_box), btn_open, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(file_box), app->btn_recent, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(file_box), app->btn_print, FALSE, FALSE, 0);

    GtkWidget *nav_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *btn_prev = make_icon_btn("go-previous-symbolic", "Предыдущая страница (Left / PageUp)");
    app->page_entry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(app->page_entry), 5);
    gtk_entry_set_alignment(GTK_ENTRY(app->page_entry), 1.0);
    gtk_widget_set_tooltip_text(app->page_entry, "Перейти к странице (Enter)");
    app->page_label = gtk_label_new("/ 0");
    GtkWidget *btn_next = make_icon_btn("go-next-symbolic", "Следующая страница (Right / PageDown)");
    gtk_box_pack_start(GTK_BOX(nav_box), btn_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(nav_box), app->page_entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(nav_box), app->page_label, FALSE, FALSE, 2);
    gtk_box_pack_start(GTK_BOX(nav_box), btn_next, FALSE, FALSE, 0);

    GtkWidget *mode_box = make_linked_box();
    app->btn_single = make_icon_toggle_btn("view-paged-symbolic", "Одна страница (Ctrl+6)");
    app->btn_cont = make_icon_toggle_btn("view-continuous-symbolic", "Непрерывная лента (Ctrl+7)");
    app->btn_facing = make_icon_toggle_btn("view-dual-symbolic", "Разворот 2 стр. (Ctrl+8)");
    gtk_box_pack_start(GTK_BOX(mode_box), app->btn_single, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mode_box), app->btn_cont, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mode_box), app->btn_facing, FALSE, FALSE, 0);

    GtkWidget *tools_box = make_linked_box();
    app->btn_search = make_icon_toggle_btn("edit-find-symbolic", "Поиск по тексту (Ctrl+F)");
    app->btn_dark = make_icon_toggle_btn("weather-clear-night-symbolic", "Ночной режим (Ctrl+Shift+D)");
    GtkWidget *btn_rotate = make_icon_btn("object-rotate-right-symbolic", "Повернуть на 90° (R / Shift+R)");
    gtk_box_pack_start(GTK_BOX(tools_box), app->btn_search, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tools_box), app->btn_dark, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tools_box), btn_rotate, FALSE, FALSE, 0);

    GtkWidget *fit_box = make_linked_box();
    app->btn_fit_w = gtk_toggle_button_new_with_label("По ширине");
    gtk_widget_set_tooltip_text(app->btn_fit_w, "По ширине окна (Ctrl+2)");
    app->btn_fit_p = gtk_toggle_button_new_with_label("Страница");
    gtk_button_set_image(GTK_BUTTON(app->btn_fit_p),
                         gtk_image_new_from_icon_name("zoom-fit-best-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(app->btn_fit_p), TRUE);
    gtk_widget_set_tooltip_text(app->btn_fit_p, "Вся страница целиком (Ctrl+0)");
    gtk_box_pack_start(GTK_BOX(fit_box), app->btn_fit_w, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fit_box), app->btn_fit_p, FALSE, FALSE, 0);

    GtkWidget *zoom_box = make_linked_box();
    GtkWidget *btn_zoom_out = make_icon_btn("zoom-out-symbolic", "Уменьшить (-)");
    GtkWidget *btn_zoom_in = make_icon_btn("zoom-in-symbolic", "Увеличить (+)");
    gtk_box_pack_start(GTK_BOX(zoom_box), btn_zoom_out, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(zoom_box), btn_zoom_in, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(toolbar), app->btn_toc, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), make_vsep(), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), file_box, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), make_vsep(), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), nav_box, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), make_vsep(), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(toolbar), mode_box, FALSE, FALSE, 0);

    gtk_box_pack_end(GTK_BOX(toolbar), zoom_box, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(toolbar), fit_box, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(toolbar), make_vsep(), FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(toolbar), tools_box, FALSE, FALSE, 0);

    /* Панель поиска */
    app->search_bar = gtk_search_bar_new();
    GtkWidget *search_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    app->search_entry = gtk_search_entry_new();
    gtk_widget_set_size_request(app->search_entry, 280, -1);
    GtkWidget *s_nav_box = make_linked_box();
    GtkWidget *btn_s_prev = make_icon_btn("go-up-symbolic", "Предыдущее совпадение (Shift+Enter)");
    GtkWidget *btn_s_next = make_icon_btn("go-down-symbolic", "Следующее совпадение (Enter)");
    gtk_box_pack_start(GTK_BOX(s_nav_box), btn_s_prev, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(s_nav_box), btn_s_next, FALSE, FALSE, 0);
    app->search_label = gtk_label_new("");

    gtk_box_pack_start(GTK_BOX(search_box), app->search_entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(search_box), s_nav_box, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(search_box), app->search_label, FALSE, FALSE, 6);
    gtk_container_add(GTK_CONTAINER(app->search_bar), search_box);
    gtk_box_pack_start(GTK_BOX(vbox), app->search_bar, FALSE, FALSE, 0);

    /* Рабочая область */
    app->paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_position(GTK_PANED(app->paned), 260);
    gtk_box_pack_start(GTK_BOX(vbox), app->paned, TRUE, TRUE, 0);

    /* Оглавление */
    app->toc_scrolled = gtk_scrolled_window_new(NULL, NULL);
    app->toc_store = gtk_tree_store_new(TOC_NUM_COLS, G_TYPE_STRING, G_TYPE_INT);
    app->toc_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(app->toc_store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(app->toc_tree), FALSE);
    gtk_tree_view_set_activate_on_single_click(GTK_TREE_VIEW(app->toc_tree), TRUE);

    GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
    g_object_set(renderer, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    GtkTreeViewColumn *col = gtk_tree_view_column_new_with_attributes("Раздел", renderer, "text", TOC_COL_TITLE, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(app->toc_tree), col);
    gtk_container_add(GTK_CONTAINER(app->toc_scrolled), app->toc_tree);
    gtk_paned_pack1(GTK_PANED(app->paned), app->toc_scrolled, FALSE, FALSE);

    /* Стек: стартовый экран недавних документов + область просмотра документа */
    app->view_stack = gtk_stack_new();

    GtkWidget *welcome_scroll = gtk_scrolled_window_new(NULL, NULL);
    GtkWidget *welcome_center = gtk_box_new(GTK_ORIENTATION_VERTICAL, 16);
    gtk_widget_set_halign(welcome_center, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(welcome_center, GTK_ALIGN_START);
    gtk_widget_set_size_request(welcome_center, 660, -1);
    gtk_widget_set_margin_top(welcome_center, 40);
    gtk_widget_set_margin_bottom(welcome_center, 40);
    gtk_widget_set_margin_start(welcome_center, 24);
    gtk_widget_set_margin_end(welcome_center, 24);

    GtkWidget *welcome_hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *welcome_title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(welcome_title), "<span size='x-large' weight='bold'>Недавние документы</span>");
    gtk_label_set_xalign(GTK_LABEL(welcome_title), 0.0f);
    GtkWidget *btn_welcome_open = gtk_button_new_with_label("Открыть файл…");
    gtk_button_set_image(GTK_BUTTON(btn_welcome_open),
                         gtk_image_new_from_icon_name("document-open-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(btn_welcome_open), TRUE);
    gtk_box_pack_start(GTK_BOX(welcome_hdr), welcome_title, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(welcome_hdr), btn_welcome_open, FALSE, FALSE, 0);

    GtkWidget *list_frame = gtk_frame_new(NULL);
    app->recent_list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(app->recent_list), GTK_SELECTION_NONE);
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(app->recent_list), TRUE);
    gtk_container_add(GTK_CONTAINER(list_frame), app->recent_list);

    gtk_box_pack_start(GTK_BOX(welcome_center), welcome_hdr, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(welcome_center), list_frame, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(welcome_scroll), welcome_center);
    gtk_stack_add_named(GTK_STACK(app->view_stack), welcome_scroll, "welcome");

    /* Область рендеринга с виртуальной прокруткой */
    app->viewport_grid = gtk_grid_new();
    app->hadj = gtk_adjustment_new(0, 0, 1, 40, 100, 100);
    app->vadj = gtk_adjustment_new(0, 0, 1, 40, 100, 100);
    app->drawing_area = gtk_drawing_area_new();
    gtk_widget_set_hexpand(app->drawing_area, TRUE);
    gtk_widget_set_vexpand(app->drawing_area, TRUE);
    gtk_widget_add_events(app->drawing_area,
                          GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                          GDK_POINTER_MOTION_MASK | GDK_SCROLL_MASK |
                          GDK_SMOOTH_SCROLL_MASK);

    app->vscrollbar = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, app->vadj);
    app->hscrollbar = gtk_scrollbar_new(GTK_ORIENTATION_HORIZONTAL, app->hadj);
    gtk_grid_attach(GTK_GRID(app->viewport_grid), app->drawing_area, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(app->viewport_grid), app->vscrollbar, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(app->viewport_grid), app->hscrollbar, 0, 1, 1, 1);
    gtk_stack_add_named(GTK_STACK(app->view_stack), app->viewport_grid, "viewer");
    gtk_stack_set_visible_child_name(GTK_STACK(app->view_stack), "welcome");
    gtk_paned_pack2(GTK_PANED(app->paned), app->view_stack, TRUE, FALSE);

    /* Сигналы */
    g_signal_connect(app->vadj, "value-changed", G_CALLBACK(on_vscroll_changed), app);
    g_signal_connect(app->hadj, "value-changed", G_CALLBACK(on_hscroll_changed), app);
    g_signal_connect(app->vscrollbar, "button-press-event", G_CALLBACK(on_vscroll_button_press), app);
    g_signal_connect(app->vscrollbar, "button-release-event", G_CALLBACK(on_vscroll_button_release), app);

    g_signal_connect(app->toc_tree, "row-activated", G_CALLBACK(on_toc_row_activated), app);
    g_signal_connect(app->drawing_area, "draw", G_CALLBACK(on_draw), app);
    g_signal_connect(app->drawing_area, "button-press-event", G_CALLBACK(on_button_press), app);
    g_signal_connect(app->drawing_area, "motion-notify-event", G_CALLBACK(on_motion_notify), app);
    g_signal_connect(app->drawing_area, "button-release-event", G_CALLBACK(on_button_release), app);
    g_signal_connect(app->drawing_area, "scroll-event", G_CALLBACK(on_scroll_event), app);
    g_signal_connect(app->drawing_area, "size-allocate", G_CALLBACK(on_size_allocate), app);

    g_signal_connect(app->search_entry, "search-changed", G_CALLBACK(on_search_changed), app);
    g_signal_connect(btn_s_prev, "clicked", G_CALLBACK(on_search_prev_btn), app);
    g_signal_connect(btn_s_next, "clicked", G_CALLBACK(on_search_next_btn), app);
    g_signal_connect(app->page_entry, "activate", G_CALLBACK(on_page_entry_activated), app);

    g_signal_connect(app->btn_toc, "toggled", G_CALLBACK(on_toc_btn), app);
    g_signal_connect(btn_open, "clicked", G_CALLBACK(on_open_clicked), app);
    g_signal_connect(btn_welcome_open, "clicked", G_CALLBACK(on_open_clicked), app);
    g_signal_connect(app->recent_list, "row-activated", G_CALLBACK(on_welcome_row_activated), app);
    g_signal_connect(app->recent_menu, "item-activated", G_CALLBACK(on_recent_item_activated), app);
    g_signal_connect(btn_prev, "clicked", G_CALLBACK(on_prev_btn), app);
    g_signal_connect(btn_next, "clicked", G_CALLBACK(on_next_btn), app);
    g_signal_connect(app->btn_single, "toggled", G_CALLBACK(on_single_btn), app);
    g_signal_connect(app->btn_cont, "toggled", G_CALLBACK(on_cont_btn), app);
    g_signal_connect(app->btn_facing, "toggled", G_CALLBACK(on_facing_btn), app);
    g_signal_connect(app->btn_print, "clicked", G_CALLBACK(on_print_btn), app);
    g_signal_connect(app->btn_fit_w, "toggled", G_CALLBACK(on_fit_w_btn), app);
    g_signal_connect(app->btn_fit_p, "toggled", G_CALLBACK(on_fit_p_btn), app);
    g_signal_connect(btn_rotate, "clicked", G_CALLBACK(on_rotate_btn), app);
    g_signal_connect(app->btn_search, "toggled", G_CALLBACK(on_search_btn), app);
    g_signal_connect(app->btn_dark, "toggled", G_CALLBACK(on_dark_btn), app);
    g_signal_connect(btn_zoom_in, "clicked", G_CALLBACK(on_zoom_in_btn), app);
    g_signal_connect(btn_zoom_out, "clicked", G_CALLBACK(on_zoom_out_btn), app);

    g_signal_connect(app->window, "key-press-event", G_CALLBACK(on_key_press), app);
    g_signal_connect(app->window, "key-release-event", G_CALLBACK(on_key_release), app);
    g_signal_connect(app->window, "focus-out-event", G_CALLBACK(on_window_focus_out), app);
    g_signal_connect(app->window, "delete-event", G_CALLBACK(on_window_delete), app);
    g_signal_connect(app->window, "destroy", G_CALLBACK(on_window_destroy), app);

    GdkDisplay *display = gtk_widget_get_display(app->window);
    app->cursor_hand = gdk_cursor_new_for_display(display, GDK_HAND2);
    app->cursor_grab = gdk_cursor_new_for_display(display, GDK_FLEUR);

    GtkTargetEntry targets[] = {{ "text/uri-list", 0, 0 }};
    gtk_drag_dest_set(app->window, GTK_DEST_DEFAULT_ALL, targets, 1, GDK_ACTION_COPY);
    g_signal_connect(app->window, "drag-data-received", G_CALLBACK(on_drag_data_received), app);

    gtk_widget_show_all(app->window);
    gtk_widget_hide(app->toc_scrolled);
    gtk_widget_hide(app->vscrollbar);
    gtk_widget_hide(app->hscrollbar);
    ui_refresh_welcome(app);
    ui_sync_toggles(app);
}
