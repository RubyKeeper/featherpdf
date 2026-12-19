#include "doc.h"
#include <dlfcn.h>
#include <string.h>

const char *doc_get_exe_dir(void) {
    static char *exe_dir = NULL;
    if (exe_dir) return exe_dir;

    char *exe_path = g_file_read_link("/proc/self/exe", NULL);
    if (exe_path) {
        exe_dir = g_path_get_dirname(exe_path);
        g_free(exe_path);
    } else {
        exe_dir = g_get_current_dir();
    }
    return exe_dir;
}

void *doc_dlopen_library(const char *const *names) {
    for (int i = 0; names[i] != NULL; i++) {
        void *handle = dlopen(names[i], RTLD_LAZY | RTLD_LOCAL);
        if (handle) return handle;
    }

    const char *dir = doc_get_exe_dir();
    for (int i = 0; names[i] != NULL; i++) {
        char *local_path = g_build_filename(dir, "lib", names[i], NULL);
        void *handle = dlopen(local_path, RTLD_LAZY | RTLD_LOCAL);
        g_free(local_path);
        if (handle) return handle;
    }

    return NULL;
}

static gboolean has_djvu_ext(const char *filename) {
    const char *dot = strrchr(filename, '.');
    if (!dot) return FALSE;
    return (g_ascii_strcasecmp(dot, ".djvu") == 0 ||
            g_ascii_strcasecmp(dot, ".djv") == 0);
}

static gboolean has_cbz_ext(const char *filename) {
    const char *dot = strrchr(filename, '.');
    if (!dot) return FALSE;
    return (g_ascii_strcasecmp(dot, ".cbz") == 0 ||
            g_ascii_strcasecmp(dot, ".cbr") == 0 ||
            g_ascii_strcasecmp(dot, ".zip") == 0 ||
            g_ascii_strcasecmp(dot, ".rar") == 0);
}

DocBackend *doc_open(const char *filename, GtkWidget *redraw_widget, GError **error) {
    if (!filename) return NULL;
    if (has_djvu_ext(filename)) {
        return doc_djvu_open(filename, redraw_widget, error);
    }
    if (has_cbz_ext(filename)) {
        return doc_cbz_open(filename, error);
    }
    return doc_pdf_open(filename, error);
}
