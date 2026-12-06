/*
 * pen_file_chooser.c
 *
 * LD_PRELOAD shim for the WPE (WebKit) browser used by the Youdao dictionary pen.
 *
 * The stock wpe-drm-minimal binary never connects to the WebKitWebView
 * "run-file-chooser" signal, so tapping an <input type=file> (e.g. the
 * DeepSeek "upload image" button) does nothing at all.
 *
 * This shim interposes a few WebKit entry points that are always called with
 * the WebKitWebView instance, connects our own "run-file-chooser" handler and
 * automatically picks photos from /userdisk/Pictures:
 *
 *   - 1st upload click on a page  -> newest photo
 *   - 2nd upload click on a page  -> 2nd newest photo
 *   - 3rd upload click on a page  -> 3rd newest photo ... (wraps around)
 *   - page (re)load / new page    -> selection restarts at the newest photo
 *
 * Build (native aarch64, inside the Debian chroot):
 *   gcc -shared -fPIC -O2 -fno-stack-protector -o libpenfilechooser.so pen_file_chooser.c
 */

#define _GNU_SOURCE

#include <dlfcn.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

typedef struct _WebKitWebView WebKitWebView;
typedef struct _WebKitFileChooserRequest WebKitFileChooserRequest;

#define PHOTO_DIR_1 "/userdisk/Pictures"
#define PHOTO_DIR_2 "/userdisk/Picture"
#define LOG_PATH "/userdisk/pen-upload.log"
#define MAX_HOOKED_VIEWS 32
#define MAX_PHOTOS 256

static void *(*real_get_settings)(WebKitWebView *) = 0;
static void (*real_load_uri)(WebKitWebView *, const char *) = 0;
static void (*real_load_html)(WebKitWebView *, const char *, const char *) = 0;
static void (*real_reload)(WebKitWebView *) = 0;
static void (*real_reload_bypass_cache)(WebKitWebView *) = 0;
static void (*real_select_files)(WebKitFileChooserRequest *, const char *const *) = 0;
static unsigned long (*real_signal_connect_data)(void *, const char *, void *,
                                                 void *, void *, int) = 0;

static WebKitWebView *hooked_views[MAX_HOOKED_VIEWS];
static int hooked_count = 0;

/* Photo list, sorted newest-first. */
static char photo_path[MAX_PHOTOS][1024];
static long photo_mtime[MAX_PHOTOS];
static long photo_nsec[MAX_PHOTOS];
static int photo_count = 0;

/* Index (into the newest-first list) used by the next file chooser request. */
static int next_index = 0;

static void log_line(const char *text, const char *extra)
{
    struct stat st;
    int fd;

    /* Keep the log small: it is written by every WebKit subprocess. */
    if (stat(LOG_PATH, &st) == 0 && st.st_size > 64 * 1024)
        unlink(LOG_PATH);

    fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0)
        return;
    if (text)
        (void)write(fd, text, strlen(text));
    if (extra)
        (void)write(fd, extra, strlen(extra));
    (void)write(fd, "\n", 1);
    close(fd);
}

static int has_image_extension(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot || !dot[1])
        return 0;
    return !strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") ||
           !strcasecmp(dot, ".png") || !strcasecmp(dot, ".webp") ||
           !strcasecmp(dot, ".bmp") || !strcasecmp(dot, ".heic") ||
           !strcasecmp(dot, ".heif") || !strcasecmp(dot, ".gif");
}

/* a is "newer" than b (mtime, then nanosecond part, then name). */
static int photo_is_newer(int a, int b)
{
    if (photo_mtime[a] != photo_mtime[b])
        return photo_mtime[a] > photo_mtime[b];
    if (photo_nsec[a] != photo_nsec[b])
        return photo_nsec[a] > photo_nsec[b];
    return strcmp(photo_path[a], photo_path[b]) > 0;
}

static void photo_swap(int a, int b)
{
    static char tmp[1024];
    long tm, tn;

    memcpy(tmp, photo_path[a], sizeof(tmp));
    memcpy(photo_path[a], photo_path[b], sizeof(photo_path[b]));
    memcpy(photo_path[b], tmp, sizeof(tmp));

    tm = photo_mtime[a];
    photo_mtime[a] = photo_mtime[b];
    photo_mtime[b] = tm;
    tn = photo_nsec[a];
    photo_nsec[a] = photo_nsec[b];
    photo_nsec[b] = tn;
}

/* Rescan the photo directories and sort the list newest-first. */
static int collect_photos(void)
{
    static const char *dirs[] = { PHOTO_DIR_1, PHOTO_DIR_2 };
    int i, j;

    photo_count = 0;

    for (i = 0; i < (int)(sizeof(dirs) / sizeof(dirs[0])); i++) {
        DIR *dir = opendir(dirs[i]);
        struct dirent *ent;
        if (!dir)
            continue;
        while ((ent = readdir(dir)) != NULL) {
            char path[1024];
            struct stat st;
            int n;

            if (ent->d_name[0] == '.')
                continue;
            if (!has_image_extension(ent->d_name))
                continue;
            if (photo_count >= MAX_PHOTOS)
                break;

            n = snprintf(path, sizeof(path), "%s/%s", dirs[i], ent->d_name);
            if (n <= 0 || (size_t)n >= sizeof(path))
                continue;
            if (stat(path, &st) != 0)
                continue;
            if (!S_ISREG(st.st_mode) || st.st_size <= 0)
                continue;

            memcpy(photo_path[photo_count], path, (size_t)n + 1);
            photo_mtime[photo_count] = (long)st.st_mtime;
#if defined(__linux__)
            photo_nsec[photo_count] = (long)st.st_mtim.tv_nsec;
#else
            photo_nsec[photo_count] = 0;
#endif
            photo_count++;
        }
        closedir(dir);
    }

    /* Selection sort, newest first. */
    for (i = 0; i + 1 < photo_count; i++) {
        int best = i;
        for (j = i + 1; j < photo_count; j++) {
            if (photo_is_newer(j, best))
                best = j;
        }
        if (best != i)
            photo_swap(i, best);
    }

    return photo_count;
}

/*
 * Copy the idx-th newest photo path into "out".  idx is taken modulo the
 * number of photos so repeated uploads cycle instead of dead-ending.
 * Returns the index actually used, or -1 when no photo exists.
 */
static int pick_photo(int idx, char *out, size_t out_len)
{
    int count = collect_photos();
    int used;
    size_t len;

    if (count <= 0)
        return -1;

    used = idx % count;
    if (used < 0)
        used = 0;

    len = strlen(photo_path[used]);
    if (len >= out_len)
        len = out_len - 1;
    memcpy(out, photo_path[used], len);
    out[len] = '\0';
    return used;
}

static void reset_selection(const char *reason)
{
    char msg[256];

    next_index = 0;
    if (reason) {
        snprintf(msg, sizeof(msg), "[pen-upload] reset selection (%s)", reason);
        log_line(msg, 0);
    }
}

static int on_run_file_chooser(WebKitWebView *view,
                               WebKitFileChooserRequest *request,
                               void *user_data)
{
    char path[1024];
    char msg[1200];
    const char *files[2];
    int used, count;

    (void)view;
    (void)user_data;

    if (!real_select_files)
        real_select_files = (void (*)(WebKitFileChooserRequest *,
                                      const char *const *))
            dlsym(RTLD_DEFAULT, "webkit_file_chooser_request_select_files");
    if (!real_select_files) {
        log_line("[pen-upload] select_files symbol missing", 0);
        return 0;
    }

    used = pick_photo(next_index, path, sizeof(path));
    if (used < 0) {
        log_line("[pen-upload] no photo found, leaving chooser untouched", 0);
        return 0;
    }
    count = photo_count;

    files[0] = path;
    files[1] = 0;
    real_select_files(request, files);

    next_index = used + 1;
    snprintf(msg, sizeof(msg), "[pen-upload] auto-selected #%d/%d: %s",
             used + 1, count, path);
    log_line(msg, 0);
    return 1;
}

static void ensure_hooked(WebKitWebView *view)
{
    int i;

    if (!view)
        return;
    for (i = 0; i < hooked_count; i++) {
        if (hooked_views[i] == view)
            return;
    }
    if (hooked_count >= MAX_HOOKED_VIEWS)
        return;

    if (!real_signal_connect_data)
        real_signal_connect_data = (unsigned long (*)(void *, const char *,
                                                      void *, void *, void *,
                                                      int))
            dlsym(RTLD_DEFAULT, "g_signal_connect_data");

    hooked_views[hooked_count++] = view;

    if (!real_signal_connect_data) {
        log_line("[pen-upload] g_signal_connect_data symbol missing", 0);
        return;
    }
    real_signal_connect_data(view, "run-file-chooser",
                             (void *)on_run_file_chooser, 0, 0, 0);
    log_line("[pen-upload] hooked run-file-chooser on view", 0);
}

void *webkit_web_view_get_settings(WebKitWebView *view)
{
    if (!real_get_settings)
        real_get_settings = (void *(*)(WebKitWebView *))
            dlsym(RTLD_NEXT, "webkit_web_view_get_settings");
    ensure_hooked(view);
    if (real_get_settings)
        return real_get_settings(view);
    return 0;
}

void webkit_web_view_load_uri(WebKitWebView *view, const char *uri)
{
    if (!real_load_uri)
        real_load_uri = (void (*)(WebKitWebView *, const char *))
            dlsym(RTLD_NEXT, "webkit_web_view_load_uri");
    ensure_hooked(view);
    reset_selection("load_uri");
    if (real_load_uri)
        real_load_uri(view, uri);
}

void webkit_web_view_load_html(WebKitWebView *view, const char *content,
                               const char *base_uri)
{
    if (!real_load_html)
        real_load_html = (void (*)(WebKitWebView *, const char *, const char *))
            dlsym(RTLD_NEXT, "webkit_web_view_load_html");
    ensure_hooked(view);
    reset_selection("load_html");
    if (real_load_html)
        real_load_html(view, content, base_uri);
}

void webkit_web_view_reload(WebKitWebView *view)
{
    if (!real_reload)
        real_reload = (void (*)(WebKitWebView *))
            dlsym(RTLD_NEXT, "webkit_web_view_reload");
    ensure_hooked(view);
    reset_selection("reload");
    if (real_reload)
        real_reload(view);
}

void webkit_web_view_reload_bypass_cache(WebKitWebView *view)
{
    if (!real_reload_bypass_cache)
        real_reload_bypass_cache = (void (*)(WebKitWebView *))
            dlsym(RTLD_NEXT, "webkit_web_view_reload_bypass_cache");
    ensure_hooked(view);
    reset_selection("reload_bypass_cache");
    if (real_reload_bypass_cache)
        real_reload_bypass_cache(view);
}

/*
 * Self test, only when PEN_UPLOAD_SELFTEST=1:
 *   PEN_UPLOAD_SELFTEST=1 LD_PRELOAD=.../libpenfilechooser.so /bin/true
 * Logs the first three picks plus one pick after a reset.
 */
static void run_selftest(void)
{
    char path[1024];
    char msg[1300];
    int i, used;

    for (i = 0; i < 3; i++) {
        used = pick_photo(next_index, path, sizeof(path));
        snprintf(msg, sizeof(msg), "[pen-selftest] pick %d -> index %d: %s",
                 i + 1, used, used < 0 ? "(none)" : path);
        log_line(msg, 0);
        if (used < 0)
            return;
        next_index = used + 1;
    }

    reset_selection("selftest");
    used = pick_photo(next_index, path, sizeof(path));
    snprintf(msg, sizeof(msg), "[pen-selftest] after reset -> index %d: %s",
             used, used < 0 ? "(none)" : path);
    log_line(msg, 0);
}

__attribute__((constructor))
static void pen_file_chooser_init(void)
{
    log_line("[pen-upload] shim loaded", 0);
    if (getenv("PEN_UPLOAD_SELFTEST"))
        run_selftest();
}
