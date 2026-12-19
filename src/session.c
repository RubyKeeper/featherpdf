#include "app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SESSION_APP_GROUP "__app__"
#define SESSION_MAX_ENTRIES 100

typedef struct {
    char *group;
    gint64 ts;
} SessionEntry;

static int session_entry_compare(const void *a, const void *b) {
    const SessionEntry *sa = (const SessionEntry *)a;
    const SessionEntry *sb = (const SessionEntry *)b;
    if (sa->ts < sb->ts) return -1;
    if (sa->ts > sb->ts) return 1;
    return 0;
}

static char *session_get_path(void) {
    return g_build_filename(g_get_user_data_dir(), "featherpdf", "sessions.ini", NULL);
}

static gboolean session_load_keyfile(GKeyFile *kf, const char *path) {
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        return TRUE;
    }
    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        char *legacy_path = g_build_filename(doc_get_exe_dir(), "sessions.ini", NULL);
        gboolean ok = g_key_file_load_from_file(kf, legacy_path, G_KEY_FILE_NONE, NULL);
        g_free(legacy_path);
        return ok;
    }
    return FALSE;
}

void session_update_toc_position(AppState *app) {
    if (!app->paned || !GTK_IS_PANED(app->paned) || gtk_widget_in_destruction(app->paned)) {
        return;
    }
    if (app->toc_scrolled && GTK_IS_WIDGET(app->toc_scrolled) &&
        gtk_widget_get_visible(app->toc_scrolled)) {
        int pos = gtk_paned_get_position(GTK_PANED(app->paned));
        if (pos >= 100 && pos <= 1000) {
            app->toc_position = pos;
        }
    }
}

static void session_prune_old_entries(GKeyFile *kf) {
    gsize n_groups = 0;
    gchar **groups = g_key_file_get_groups(kf, &n_groups);
    if (!groups) return;

    GArray *docs = g_array_new(FALSE, FALSE, sizeof(SessionEntry));
    for (gsize i = 0; i < n_groups; i++) {
        if (strcmp(groups[i], SESSION_APP_GROUP) == 0) continue;
        gint64 ts = 0;
        if (g_key_file_has_key(kf, groups[i], "last_access", NULL)) {
            ts = g_key_file_get_int64(kf, groups[i], "last_access", NULL);
        }
        SessionEntry e = { .group = groups[i], .ts = ts };
        g_array_append_val(docs, e);
    }

    if ((int)docs->len > SESSION_MAX_ENTRIES) {
        qsort(docs->data, docs->len, sizeof(SessionEntry), session_entry_compare);
        int to_remove = (int)docs->len - SESSION_MAX_ENTRIES;
        for (int i = 0; i < to_remove; i++) {
            SessionEntry *e = &g_array_index(docs, SessionEntry, i);
            g_key_file_remove_group(kf, e->group, NULL);
        }
    }

    g_array_free(docs, TRUE);
    g_strfreev(groups);
}

static void session_save_app_settings_to_kf(AppState *app, GKeyFile *kf) {
    session_update_toc_position(app);
    int toc_pos = (app->toc_position >= 100 && app->toc_position <= 1000) ? app->toc_position : 260;
    g_key_file_set_boolean(kf, SESSION_APP_GROUP, "dark_mode", app->dark_mode);
    g_key_file_set_integer(kf, SESSION_APP_GROUP, "toc_position", toc_pos);
}

void session_load_app_settings(AppState *app) {
    char *path = session_get_path();
    GKeyFile *kf = g_key_file_new();

    if (session_load_keyfile(kf, path) &&
        g_key_file_has_group(kf, SESSION_APP_GROUP)) {
        if (g_key_file_has_key(kf, SESSION_APP_GROUP, "dark_mode", NULL)) {
            app->dark_mode = g_key_file_get_boolean(kf, SESSION_APP_GROUP, "dark_mode", NULL);
        }
        if (g_key_file_has_key(kf, SESSION_APP_GROUP, "toc_position", NULL)) {
            int pos = g_key_file_get_integer(kf, SESSION_APP_GROUP, "toc_position", NULL);
            if (pos >= 100 && pos <= 1000) {
                app->toc_position = pos;
                if (app->paned) {
                    gtk_paned_set_position(GTK_PANED(app->paned), pos);
                }
            }
        }
    }

    g_key_file_free(kf);
    g_free(path);
    ui_sync_toggles(app);
}

void session_save_for_current(AppState *app) {
    char *path = session_get_path();
    GKeyFile *kf = g_key_file_new();
    session_load_keyfile(kf, path);

    session_save_app_settings_to_kf(app, kf);

    if (app->current_path && app->doc) {
        gchar *group = g_compute_checksum_for_string(G_CHECKSUM_MD5, app->current_path, -1);
        g_key_file_set_string(kf, group, "path", app->current_path);
        g_key_file_set_integer(kf, group, "page", app->current_page);
        g_key_file_set_double(kf, group, "zoom", app->zoom);
        g_key_file_set_integer(kf, group, "zoom_mode", app->zoom_mode);
        g_key_file_set_integer(kf, group, "view_mode", app->view_mode);
        g_key_file_set_integer(kf, group, "rotation", app->rotation);
        g_key_file_set_int64(kf, group, "last_access", g_get_real_time());
        g_free(group);
        session_prune_old_entries(kf);
    }

    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    g_free(dir);

    gsize len;
    gchar *data = g_key_file_to_data(kf, &len, NULL);
    GError *err = NULL;
    if (!g_file_set_contents(path, data, len, &err)) {
        fprintf(stderr, "Не удалось сохранить сессию в %s: %s\n",
                path, err ? err->message : "ошибка записи");
        if (err) g_error_free(err);
    }

    g_free(data);
    g_key_file_free(kf);
    g_free(path);
}

gboolean session_restore(AppState *app, const char *filename) {
    char *path = session_get_path();
    GKeyFile *kf = g_key_file_new();
    gboolean restored = FALSE;

    if (session_load_keyfile(kf, path)) {
        gchar *group = g_compute_checksum_for_string(G_CHECKSUM_MD5, filename, -1);
        if (g_key_file_has_group(kf, group)) {
            int page = g_key_file_get_integer(kf, group, "page", NULL);
            double zoom = g_key_file_get_double(kf, group, "zoom", NULL);
            int view_mode = g_key_file_get_integer(kf, group, "view_mode", NULL);

            if (page >= 0 && page < app->page_count) {
                app->current_page = page;
            }
            if (zoom >= 0.2 && zoom <= 6.0) {
                app->zoom = zoom;
            }
            if (g_key_file_has_key(kf, group, "zoom_mode", NULL)) {
                int zoom_mode = g_key_file_get_integer(kf, group, "zoom_mode", NULL);
                if (zoom_mode >= ZOOM_MANUAL && zoom_mode <= ZOOM_FIT_PAGE) {
                    app->zoom_mode = zoom_mode;
                }
            } else if (zoom >= 0.2 && zoom <= 6.0) {
                app->zoom_mode = ZOOM_MANUAL;
            }
            if (view_mode >= VIEW_SINGLE && view_mode <= VIEW_FACING) {
                app->view_mode = view_mode;
            }
            if (g_key_file_has_key(kf, group, "rotation", NULL)) {
                int rot = g_key_file_get_integer(kf, group, "rotation", NULL);
                if (rot >= 0 && rot <= 3) {
                    app->rotation = rot;
                }
            }
            restored = TRUE;
        }
        g_free(group);
    }

    g_key_file_free(kf);
    g_free(path);
    return restored;
}

static int recent_item_compare_desc(const void *a, const void *b) {
    const RecentSessionItem *ra = (const RecentSessionItem *)a;
    const RecentSessionItem *rb = (const RecentSessionItem *)b;
    if (ra->ts > rb->ts) return -1;
    if (ra->ts < rb->ts) return 1;
    return 0;
}

GArray *session_get_recent(int max_items) {
    GArray *res = g_array_new(FALSE, FALSE, sizeof(RecentSessionItem));
    char *path = session_get_path();
    GKeyFile *kf = g_key_file_new();

    if (session_load_keyfile(kf, path)) {
        gsize n_groups = 0;
        gchar **groups = g_key_file_get_groups(kf, &n_groups);
        for (gsize i = 0; groups && i < n_groups; i++) {
            if (strcmp(groups[i], SESSION_APP_GROUP) == 0) continue;
            gchar *doc_path = g_key_file_get_string(kf, groups[i], "path", NULL);
            if (!doc_path || !g_file_test(doc_path, G_FILE_TEST_EXISTS)) {
                g_free(doc_path);
                continue;
            }
            int page = g_key_file_get_integer(kf, groups[i], "page", NULL);
            gint64 ts = g_key_file_get_int64(kf, groups[i], "last_access", NULL);
            RecentSessionItem item = {
                .path = doc_path,
                .page = (page >= 0) ? page : 0,
                .ts = ts
            };
            g_array_append_val(res, item);
        }
        g_strfreev(groups);
    }

    if (res->len > 1) {
        qsort(res->data, res->len, sizeof(RecentSessionItem), recent_item_compare_desc);
    }
    if (max_items > 0 && (int)res->len > max_items) {
        for (guint i = (guint)max_items; i < res->len; i++) {
            g_free(g_array_index(res, RecentSessionItem, i).path);
        }
        g_array_set_size(res, (guint)max_items);
    }

    g_key_file_free(kf);
    g_free(path);
    return res;
}
