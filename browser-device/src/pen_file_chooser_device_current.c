/*
 * pen_file_chooser.c
 *
 * LD_PRELOAD shim for the WPE (WebKit) browser used by the Youdao dictionary
 * pen.
 *
 * v1 behaviour: tapping an <input type=file> silently picked the newest photo
 * in /userdisk/Pictures (and the next newest on every following tap).
 *
 * v2 behaviour: tapping the input shows a small in-page sheet:
 *
 *     [ 闂備胶鎳撻崲鑼矓閸洖鐭?]                 -> /userdisk/pen_photo captures a fresh
 *                                 1080x1920 JPEG into /userdisk/Pictures
 *     [ 濠电偛顕慨鏉懨瑰畡鎳婅寰勯幇顒傤槰闁诲繒鍋犻崑鎰版偡閹邦優褰掓嚃閳轰絿銉╂煕濞嗗繘鍙勯柟?]        -> same auto-pick as v1 (newest first)
 *     [ 闂備礁鎲￠悷锕傛偋濡ゅ啰鐭?]
 *
 * The sheet is plain DOM injected with webkit_web_view_evaluate_javascript().
 * It talks back through a WebKit script message handler, with document.title
 * as a fallback channel.  There is no GTK dialog and no DRM access, so the
 * sheet can be shown while WPE owns the display and the camera ISP is free.
 *
 * Set PEN_UPLOAD_CHOICE=0 to restore the old auto-pick behaviour.
 *
 * Build (native aarch64, inside the Debian chroot):
 *   gcc -shared -fPIC -O2 -fno-stack-protector -o libpenfilechooser.so pen_file_chooser.c
 */

#define _GNU_SOURCE

#include <dlfcn.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct _WebKitWebView WebKitWebView;
typedef struct _WebKitFileChooserRequest WebKitFileChooserRequest;
typedef struct _WebKitUserContentManager WebKitUserContentManager;
typedef struct _JSCValue JSCValue;
typedef struct _GAsyncResult GAsyncResult;

typedef int GPid;
typedef int gboolean;
typedef unsigned int guint;
typedef int gint;

typedef void (*EvalCallback)(void *source, GAsyncResult *res, void *data);
typedef void (*ChildWatchFunc)(GPid pid, gint status, void *data);
typedef gboolean (*TimeoutFunc)(void *data);

#define PHOTO_DIR_1 "/userdisk/Pictures"
#define PHOTO_DIR_2 "/userdisk/Picture"
#define PHOTO_HELPER "/userdisk/pen_photo"
#define PREVIEW_HELPER "/userdisk/pen_preview"
#define PREVIEW_FILE "/tmp/pen-preview.jpg"
#define THUMB_DIR "/userdisk/Pictures/.pen-thumbs"
#define HTTP_PORT 18765
#define HTTP_BASE "http://127.0.0.1:18765"
#define LOG_PATH "/userdisk/pen-upload.log"
#define CHOICE_PREFIX "penchoice:"
#define CHOICE_PREFIX_LEN 10
#define MSG_HANDLER_NAME "penchooser"

#define MAX_HOOKED_VIEWS 32
#define MAX_HOOKED_UCM 32
#define MAX_PHOTOS 256
#define MAX_GALLERY 96

/* Photos taken for an upload are only a hand-off to the page. Keep them long
   enough for the request to finish, then remove them so the album does not
   fill up with PEN_*.jpg throw-aways. */
#define PEN_PHOTO_TTL_DEFAULT 180
#define PEN_PHOTO_SWEEP_AGE 600
#define PEN_PENDING_MAX 32

/* Captive-portal support: page loads that fail because the Wi-Fi network
   wants a browser login trigger a connectivity probe; a portal URL is then
   opened in the current view. */
#define PEN_PORTAL_FILE "/userdisk/.pen_portal.url"
#define PEN_NETCHECK_SCRIPT "/userdisk/pen-netcheck.sh"
#define PEN_NETCHECK_OUT "/tmp/pen-netcheck.out"
#define PEN_NETCHECK_MIN_INTERVAL 25
#define PEN_PORTAL_ACTIVE_TTL 900

/* Lightweight page profile: stops CSS animations/transitions and removes the
   expensive backdrop blur. Remove /userdisk/.pen_lite_mode to disable. */
#define PEN_LITE_FLAG "/userdisk/.pen_lite_mode"

/* G_SPAWN_DO_NOT_REAP_CHILD: we reap the child through g_child_watch_add(). */
#define SPAWN_FLAGS_DO_NOT_REAP 2

/* ------------------------------------------------------------------ */
/* WebKit / GLib entry points (resolved lazily; no dev headers needed) */
/* ------------------------------------------------------------------ */

static void *(*real_get_settings)(WebKitWebView *) = 0;
static void (*real_load_uri)(WebKitWebView *, const char *) = 0;
static void (*real_load_html)(WebKitWebView *, const char *, const char *) = 0;
static void (*real_reload)(WebKitWebView *) = 0;
static void (*real_reload_bypass_cache)(WebKitWebView *) = 0;

static void (*real_select_files)(WebKitFileChooserRequest *,
                                 const char *const *) = 0;
static gboolean (*real_get_select_multiple)(WebKitFileChooserRequest *) = 0;
static void (*real_cancel_request)(WebKitFileChooserRequest *) = 0;
static WebKitUserContentManager *(*real_get_ucm)(WebKitWebView *) = 0;
static gboolean (*real_register_handler)(WebKitUserContentManager *,
                                         const char *, const char *) = 0;
static void (*real_eval_js)(WebKitWebView *, const char *, long, const char *,
                            const char *, void *, EvalCallback, void *) = 0;
static void *(*real_eval_finish)(WebKitWebView *, GAsyncResult *, void *) = 0;
static char *(*real_jsc_to_string)(JSCValue *) = 0;
static const char *(*real_get_title)(WebKitWebView *) = 0;

static unsigned long (*real_signal_connect_data)(void *, const char *, void *,
                                                 void *, void *, int) = 0;

static void *(*real_object_ref)(void *) = 0;
static void (*real_object_unref)(void *) = 0;
static void (*real_free)(void *) = 0;

static gboolean (*real_spawn_async)(const char *, char **, char **, int,
                                    void *, void *, GPid *, void *) = 0;
static guint (*real_child_watch_add)(GPid, ChildWatchFunc, void *) = 0;
static guint (*real_timeout_add)(guint, TimeoutFunc, void *) = 0;
static gboolean (*real_source_remove)(guint) = 0;

static WebKitWebView *hooked_views[MAX_HOOKED_VIEWS];
static int hooked_count = 0;
static WebKitUserContentManager *hooked_ucms[MAX_HOOKED_UCM];
static int hooked_ucm_count = 0;

static int on_run_file_chooser(WebKitWebView *view,
                               WebKitFileChooserRequest *request,
                               void *user_data);
static gboolean on_capture_timeout(void *data);
static void on_eval_done(void *source, GAsyncResult *res, void *data);
static void eval_js(WebKitWebView *view, const char *script);

/* ------------------------------------------------------------------ */
/* Photo list (v1 behaviour)                                          */
/* ------------------------------------------------------------------ */

static char photo_path[MAX_PHOTOS][1024];
static long photo_mtime[MAX_PHOTOS];
static long photo_nsec[MAX_PHOTOS];
static int photo_count = 0;
static int next_index = 0;

/* ------------------------------------------------------------------ */
/* Pending chooser state                                              */
/* ------------------------------------------------------------------ */

static struct {
    WebKitWebView *view;              /* strong ref while the sheet is up */
    WebKitFileChooserRequest *req;    /* strong ref while the sheet is up */
    GPid pid;                         /* running pen_photo, 0 if none */
    GPid preview_pid;                 /* running pen_preview, 0 if none */
    guint timeout_id;                 /* capture watchdog */
    char path[512];                   /* output path for this capture */
    int busy;                         /* pen_photo is running */
    int active;                       /* sheet is on screen */
    int multiple;                     /* page allows selecting several files */
} chooser;

/* Gallery snapshot used by both the in-page UI and the local HTTP server. */
static char gallery_path[MAX_GALLERY][1024];
static char gallery_name[MAX_GALLERY][256];
static int gallery_count = 0;
static pthread_mutex_t gallery_lock = PTHREAD_MUTEX_INITIALIZER;

/* Captured photos waiting to be removed once the page had time to read them. */
static char pending_path[PEN_PENDING_MAX][512];
static time_t pending_at[PEN_PENDING_MAX];
static int pending_count = 0;
static pthread_mutex_t pending_lock = PTHREAD_MUTEX_INITIALIZER;
static int pending_thread_started = 0;

/* Captive-portal redirect hand-off (written by the probe thread, consumed by
   the main-loop timer, which is the only place allowed to touch the view). */
static char portal_ready[1024];
static int portal_ready_flag = 0;
static pthread_mutex_t portal_lock = PTHREAD_MUTEX_INITIALIZER;
static char portal_last_url[1024];
static char portal_return_url[1024];
static time_t portal_last_at = 0;
static time_t portal_probe_at = 0;
static int portal_probe_running = 0;
static int portal_active = 0;
static int portal_back_flag = 0;
static int portal_online_hits = 0;
static time_t portal_active_until = 0;

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static void log_msg(const char *fmt, ...)
{
    char body[2048];
    char line[2100];
    char stamp[32];
    struct stat st;
    struct tm tm;
    time_t now;
    va_list ap;
    int n, m, fd;

    if (stat(LOG_PATH, &st) == 0 && st.st_size > 128 * 1024)
        unlink(LOG_PATH);

    now = time(NULL);
    localtime_r(&now, &tm);
    strftime(stamp, sizeof(stamp), "%m-%d %H:%M:%S", &tm);

    va_start(ap, fmt);
    n = vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if ((size_t)n >= sizeof(body))
        n = (int)sizeof(body) - 1;

    m = snprintf(line, sizeof(line), "[%s] %.*s\n", stamp, n, body);
    if (m <= 0)
        return;
    if ((size_t)m > sizeof(line))
        m = (int)sizeof(line);

    fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0)
        return;
    (void)write(fd, line, (size_t)m);
    close(fd);
}

static int debug_enabled(void)
{
    static int cached = -1;
    if (cached < 0) {
        const char *e = getenv("PEN_UPLOAD_DEBUG");
        cached = ((e && *e && strcmp(e, "0") != 0) ||
                  access("/userdisk/pen-upload.debug", F_OK) == 0)
                     ? 1
                     : 0;
    }
    return cached;
}

static int choice_ui_enabled(void)
{
    const char *e = getenv("PEN_UPLOAD_CHOICE");
    if (!e || !*e)
        return 1;
    if (!strcmp(e, "0") || !strcasecmp(e, "off") ||
        !strcasecmp(e, "false") || !strcasecmp(e, "no"))
        return 0;
    return 1;
}

static void resolve_symbols(void)
{
    static int done = 0;
    if (done)
        return;
    done = 1;

    real_select_files = (void (*)(WebKitFileChooserRequest *,
                                  const char *const *))
        dlsym(RTLD_DEFAULT, "webkit_file_chooser_request_select_files");
    real_cancel_request = (void (*)(WebKitFileChooserRequest *))
        dlsym(RTLD_DEFAULT, "webkit_file_chooser_request_cancel");
    real_get_select_multiple =
        (gboolean (*)(WebKitFileChooserRequest *))
            dlsym(RTLD_DEFAULT,
                  "webkit_file_chooser_request_get_select_multiple");
    real_get_ucm = (WebKitUserContentManager *(*)(WebKitWebView *))
        dlsym(RTLD_DEFAULT, "webkit_web_view_get_user_content_manager");
    real_register_handler = (gboolean (*)(WebKitUserContentManager *,
                                          const char *, const char *))
        dlsym(RTLD_DEFAULT,
              "webkit_user_content_manager_register_script_message_handler");
    real_eval_js = (void (*)(WebKitWebView *, const char *, long,
                             const char *, const char *, void *,
                             EvalCallback, void *))
        dlsym(RTLD_DEFAULT, "webkit_web_view_evaluate_javascript");
    real_eval_finish = (void *(*)(WebKitWebView *, GAsyncResult *, void *))
        dlsym(RTLD_DEFAULT, "webkit_web_view_evaluate_javascript_finish");
    real_jsc_to_string = (char *(*)(JSCValue *))
        dlsym(RTLD_DEFAULT, "jsc_value_to_string");
    real_get_title = (const char *(*)(WebKitWebView *))
        dlsym(RTLD_DEFAULT, "webkit_web_view_get_title");

    real_signal_connect_data = (unsigned long (*)(void *, const char *, void *,
                                                  void *, void *, int))
        dlsym(RTLD_DEFAULT, "g_signal_connect_data");

    real_object_ref = (void *(*)(void *))dlsym(RTLD_DEFAULT, "g_object_ref");
    real_object_unref = (void (*)(void *))
        dlsym(RTLD_DEFAULT, "g_object_unref");
    real_free = (void (*)(void *))dlsym(RTLD_DEFAULT, "g_free");

    real_spawn_async = (gboolean (*)(const char *, char **, char **, int,
                                     void *, void *, GPid *, void *))
        dlsym(RTLD_DEFAULT, "g_spawn_async");
    real_child_watch_add = (guint (*)(GPid, ChildWatchFunc, void *))
        dlsym(RTLD_DEFAULT, "g_child_watch_add");
    real_timeout_add = (guint (*)(guint, TimeoutFunc, void *))
        dlsym(RTLD_DEFAULT, "g_timeout_add");
    real_source_remove = (gboolean (*)(guint))
        dlsym(RTLD_DEFAULT, "g_source_remove");
}

/* ------------------------------------------------------------------ */
/* Photo collection (unchanged v1 logic)                              */
/* ------------------------------------------------------------------ */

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
    next_index = 0;
    if (reason && debug_enabled())
        log_msg("reset selection (%s)", reason);
}

/* ------------------------------------------------------------------ */
/* In-page sheet                                                      */
/* ------------------------------------------------------------------ */

/* Escape a C string for embedding in a JavaScript single-quoted literal. */
static char *js_quote(const char *src)
{
    size_t len = src ? strlen(src) : 0;
    char *out = malloc(len * 6 + 3);
    size_t i, j = 0;

    if (!out)
        return 0;
    out[j++] = '\'';
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)src[i];
        switch (c) {
        case '\\': out[j++] = '\\'; out[j++] = '\\'; break;
        case '\'': out[j++] = '\\'; out[j++] = '\''; break;
        case '"': out[j++] = '\\'; out[j++] = '"'; break;
        case '\n': out[j++] = '\\'; out[j++] = 'n'; break;
        case '\r': out[j++] = '\\'; out[j++] = 'r'; break;
        case '<': out[j++] = '\\'; out[j++] = 'x'; out[j++] = '3'; out[j++] = 'c'; break;
        case '>': out[j++] = '\\'; out[j++] = 'x'; out[j++] = '3'; out[j++] = 'e'; break;
        default:
            if (c < 0x20) {
                j += (size_t)snprintf(out + j, 8, "\\x%02x", c);
            } else {
                out[j++] = (char)c;
            }
        }
    }
    out[j++] = '\'';
    out[j] = 0;
    return out;
}

/* ------------------------------------------------------------------ */
/* Captured-photo lifetime                                            */
/* ------------------------------------------------------------------ */

static int pen_photo_ttl(void)
{
    const char *e = getenv("PEN_PHOTO_TTL");
    int v = (e && *e) ? atoi(e) : 0;

    if (v < 30)
        v = PEN_PHOTO_TTL_DEFAULT;
    return v;
}

static void pending_remove_at(int i)
{
    if (i < 0 || i >= pending_count)
        return;
    if (i + 1 < pending_count) {
        memmove(pending_path[i], pending_path[i + 1],
                (size_t)(pending_count - i - 1) * sizeof(pending_path[0]));
        memmove(&pending_at[i], &pending_at[i + 1],
                (size_t)(pending_count - i - 1) * sizeof(pending_at[0]));
    }
    pending_count--;
}

static void pending_add(const char *path)
{
    int i;

    if (!path || !*path)
        return;

    pthread_mutex_lock(&pending_lock);
    for (i = 0; i < pending_count; i++) {
        if (!strcmp(pending_path[i], path)) {
            pending_at[i] = time(NULL);
            pthread_mutex_unlock(&pending_lock);
            return;
        }
    }
    if (pending_count >= PEN_PENDING_MAX) {
        if (unlink(pending_path[0]) == 0)
            log_msg("auto-delete (queue full): %s", pending_path[0]);
        pending_remove_at(0);
    }
    snprintf(pending_path[pending_count], sizeof(pending_path[0]), "%s", path);
    pending_at[pending_count] = time(NULL);
    pending_count++;
    pthread_mutex_unlock(&pending_lock);

    log_msg("auto-delete queued in %ds: %s", pen_photo_ttl(), path);
}

static void *pending_thread(void *arg)
{
    (void)arg;

    for (;;) {
        int i = 0;
        time_t now;

        sleep(5);
        now = time(NULL);

        pthread_mutex_lock(&pending_lock);
        while (i < pending_count) {
            if (now - pending_at[i] >= pen_photo_ttl()) {
                if (unlink(pending_path[i]) == 0)
                    log_msg("auto-deleted captured photo: %s",
                            pending_path[i]);
                pending_remove_at(i);
            } else {
                i++;
            }
        }
        pthread_mutex_unlock(&pending_lock);
    }
    return 0;
}

static void start_pending_thread(void)
{
    pthread_t tid;

    if (pending_thread_started)
        return;
    pending_thread_started = 1;
    if (pthread_create(&tid, 0, pending_thread, 0) == 0)
        pthread_detach(tid);
}

/* Remove PEN_* leftovers from an earlier session (never IMG_* photos). */
static void sweep_stale_captures(void)
{
    static const char *dirs[] = { PHOTO_DIR_1, PHOTO_DIR_2 };
    time_t now = time(NULL);
    int i;

    for (i = 0; i < (int)(sizeof(dirs) / sizeof(dirs[0])); i++) {
        DIR *dir = opendir(dirs[i]);
        struct dirent *ent;

        if (!dir)
            continue;
        while ((ent = readdir(dir)) != NULL) {
            char path[1024];
            struct stat st;

            if (strncmp(ent->d_name, "PEN_", 4) != 0)
                continue;
            snprintf(path, sizeof(path), "%s/%s", dirs[i], ent->d_name);
            if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
                continue;
            if (now - (time_t)st.st_mtime < PEN_PHOTO_SWEEP_AGE)
                continue;
            if (unlink(path) == 0)
                log_msg("swept stale capture: %s", path);
        }
        closedir(dir);
    }
}

/* Remove the old index-named thumbnail cache (0.jpg, 1.jpg, ...), which could
   show the wrong photo after a capture shifted the list. */
static void sweep_old_thumbs(void)
{
    DIR *dir = opendir(THUMB_DIR);
    struct dirent *ent;
    time_t now = time(NULL);
    int removed = 0;

    if (!dir)
        return;
    while ((ent = readdir(dir)) != NULL) {
        const char *name = ent->d_name;
        size_t len = strlen(name);
        size_t i;
        int numeric = 1;
        char path[1024];
        struct stat st;

        if (len < 5 || strcmp(name + len - 4, ".jpg") != 0)
            continue;
        for (i = 0; i + 4 < len; i++) {
            if (name[i] < '0' || name[i] > '9') {
                numeric = 0;
                break;
            }
        }
        if (!numeric)
            continue;
        snprintf(path, sizeof(path), "%s/%s", THUMB_DIR, name);
        if (stat(path, &st) != 0 || now - (time_t)st.st_mtime < 2 * 86400)
            continue;
        if (unlink(path) == 0)
            removed++;
    }
    closedir(dir);
    if (removed)
        log_msg("removed %d legacy thumbnails", removed);
}

/* ------------------------------------------------------------------ */
/* Captive portal                                                     */
/* ------------------------------------------------------------------ */

static void *portal_probe_thread(void *arg)
{
    (void)arg;
    {
        int rc = system("env -u LD_LIBRARY_PATH -u LD_PRELOAD -u LD_AUDIT "
                        "/bin/sh " PEN_NETCHECK_SCRIPT " >" PEN_NETCHECK_OUT
                        " 2>/dev/null");

        if (rc == 0) {
            int fd = open(PEN_NETCHECK_OUT, O_RDONLY);
            char url[1024];
            ssize_t n = 0;

            if (fd >= 0) {
                n = read(fd, url, sizeof(url) - 1);
                close(fd);
            }
            if (n > 0) {
                char *end;

                url[n] = 0;
                while (n > 0 && (url[n - 1] == '\n' || url[n - 1] == '\r' ||
                                 url[n - 1] == ' '))
                    url[--n] = 0;
                end = strchr(url, '\n');
                if (end)
                    *end = 0;
                if ((!strncmp(url, "http://", 7) ||
                     !strncmp(url, "https://", 8)) &&
                    strcmp(url, portal_last_url) != 0) {
                    pthread_mutex_lock(&portal_lock);
                    snprintf(portal_ready, sizeof(portal_ready), "%s", url);
                    portal_ready_flag = 1;
                    pthread_mutex_unlock(&portal_lock);
                    log_msg("captive portal detected: %s", url);
                } else if (url[0]) {
                    log_msg("captive portal unchanged: %s", url);
                }
            }
            portal_online_hits = 0;
        } else if (portal_active) {
            /* The login page is up and the network now answers normally. Two
               clean probes in a row are required to leave the portal page. */
            if (++portal_online_hits >= 2) {
                portal_online_hits = 0;
                pthread_mutex_lock(&portal_lock);
                if (portal_return_url[0])
                    portal_back_flag = 1;
                pthread_mutex_unlock(&portal_lock);
                if (portal_back_flag)
                    log_msg("network is online again: %s", portal_return_url);
            }
        }
    }
    unlink(PEN_NETCHECK_OUT);
    portal_probe_running = 0;
    return 0;
}

static void start_portal_probe(void)
{
    pthread_t tid;
    time_t now = time(NULL);

    if (portal_probe_running)
        return;
    if (now - portal_probe_at < PEN_NETCHECK_MIN_INTERVAL)
        return;
    if (access(PEN_NETCHECK_SCRIPT, X_OK) != 0)
        return;
    portal_probe_at = now;
    portal_probe_running = 1;
    if (pthread_create(&tid, 0, portal_probe_thread, 0) == 0)
        pthread_detach(tid);
    else
        portal_probe_running = 0;
}

static void portal_redirect(WebKitWebView *view, const char *url)
{
    char *q = js_quote(url);
    char js[1400];

    snprintf(js, sizeof(js), "try{location.replace(%s);}catch(e){}",
             q ? q : "''");
    free(q);
    log_msg("opening page: %s", url);
    eval_js(view, js);
    snprintf(portal_last_url, sizeof(portal_last_url), "%s", url);
}

/* Called from the main loop only. */
static void portal_pump(WebKitWebView *view)
{
    char url[1024];
    int have = 0;

    if (portal_ready_flag) {
        pthread_mutex_lock(&portal_lock);
        if (portal_ready_flag) {
            snprintf(url, sizeof(url), "%s", portal_ready);
            portal_ready_flag = 0;
            have = 1;
        }
        pthread_mutex_unlock(&portal_lock);
    }

    if (have && view) {
        if (strcmp(url, portal_last_url) != 0) {
            portal_active = 1;
            portal_active_until = time(NULL) + PEN_PORTAL_ACTIVE_TTL;
            portal_online_hits = 0;
            portal_redirect(view, url);
        }
    }

    /* Logged in: go back to the page the user was trying to open. */
    if (!have && portal_back_flag && view) {
        char back[1024];

        portal_back_flag = 0;
        pthread_mutex_lock(&portal_lock);
        snprintf(back, sizeof(back), "%s", portal_return_url);
        portal_return_url[0] = 0;
        pthread_mutex_unlock(&portal_lock);
        portal_active = 0;
        if (back[0]) {
            log_msg("returning after portal login: %s", back);
            portal_redirect(view, back);
        }
    }

    /* A file dropped by hand (or by pen-portal-watch.sh) opens the page once. */
    if (!have && view) {
        struct stat st;
        int fd;

        if (stat(PEN_PORTAL_FILE, &st) != 0 || st.st_size <= 0)
            return; /* an empty file is being written: retry next tick */

        fd = open(PEN_PORTAL_FILE, O_RDONLY);
        if (fd >= 0) {
            ssize_t n = read(fd, url, sizeof(url) - 1);

            close(fd);
            if (n > 0)
                url[n] = 0;
            else
                url[0] = 0;
            if (!url[0])
                return;
            while (n > 0 && (url[n - 1] == '\n' || url[n - 1] == '\r' ||
                             url[n - 1] == ' '))
                url[--n] = 0;
            unlink(PEN_PORTAL_FILE);
            /* The drop file is root-owned; accept file:// as well so a local
               diagnostic page can be opened by hand. */
            if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8) ||
                !strncmp(url, "file://", 7)) {
                if (strcmp(url, portal_last_url) != 0) {
                    log_msg("drop file url: %s", url);
                    portal_redirect(view, url);
                } else {
                    log_msg("drop file ignored (already open): %s", url);
                }
            } else {
                log_msg("drop file ignored (bad url): %.80s", url);
            }
        }
    }
}

/* A page load failed: maybe the Wi-Fi wants a browser login first. */
static gboolean on_load_failed(WebKitWebView *view, int load_event,
                               const char *failing_uri, void *error,
                               void *data)
{
    (void)load_event;
    (void)error;
    (void)data;
    log_msg("load failed: %s", failing_uri ? failing_uri : "(unknown)");
    if (view) {
        if (failing_uri &&
            (!strncmp(failing_uri, "http://", 7) ||
             !strncmp(failing_uri, "https://", 8)) &&
            strcmp(failing_uri, portal_last_url) != 0) {
            pthread_mutex_lock(&portal_lock);
            snprintf(portal_return_url, sizeof(portal_return_url), "%s",
                     failing_uri);
            pthread_mutex_unlock(&portal_lock);
        }
        start_portal_probe();
    }
    return 0; /* keep the default error handling */
}

/* Lightweight page profile for slow CPU rendering (see PEN_LITE_FLAG). */
static gboolean on_load_changed(WebKitWebView *view, int load_event,
                                void *data)
{
    static const char lite_js[] =
        "(function(){if(window.__penLite)return;window.__penLite=1;"
        "var c='*,*::before,*::after{"
        "backdrop-filter:none!important;-webkit-backdrop-filter:none!important;"
        "animation-duration:.01ms!important;animation-delay:0s!important;"
        "animation-iteration-count:1!important;"
        "transition-duration:.01ms!important;transition-delay:0s!important;"
        "scroll-behavior:auto!important}';"
        "var s=document.createElement('style');s.id='__pen_lite';"
        "s.textContent=c;"
        "(document.head||document.documentElement).appendChild(s);"
        "})();";

    (void)data;
    if (load_event != 3) /* WEBKIT_LOAD_FINISHED */
        return 0;
    if (access(PEN_LITE_FLAG, F_OK) != 0)
        return 0;
    if (view)
        eval_js(view, lite_js);
    return 0;
}

/* Build the in-page chooser with the current gallery snapshot embedded. */
static char *build_chooser_js(void)
{
    static const char head[] =
        "(function(){"
        "window.__penInj=(window.__penInj||0)+1;"
        "var ID='__pen_chooser',BASE='" HTTP_BASE "';"
        "var old=document.getElementById(ID);"
        "if(old&&old.parentNode)old.parentNode.removeChild(old);"
        "var root=document.createElement('div');"
        "root.id=ID;"
        "root.style.cssText='position:fixed;left:0;top:0;right:0;bottom:0;"
        "z-index:2147483647;background:rgba(0,0,0,0.62);display:flex;"
        "align-items:center;justify-content:center;font-family:sans-serif;"
        "touch-action:none;-webkit-user-select:none;user-select:none;"
        "-webkit-tap-highlight-color:transparent;';"
        "var card=document.createElement('div');"
        "card.style.cssText='width:94vw;max-width:440px;max-height:86vh;"
        "box-sizing:border-box;overflow-y:auto;-webkit-overflow-scrolling:touch;"
        "background:#fff;border-radius:18px;padding:16px 16px 12px;"
        "box-shadow:0 10px 34px rgba(0,0,0,0.4);color:#202124;';"
        "root.appendChild(card);"
        "(document.body||document.documentElement).appendChild(root);"
        "window.__penOvl=root;"
        "window.__penOrigTitle=document.title;"
        "function mk(tag,css,text){"
        "var e=document.createElement(tag);"
        "if(css)e.style.cssText=css;"
        "if(text!=null)e.textContent=text;"
        "return e;"
        "}"
        "function send(v){"
        "try{"
        "if(window.webkit&&window.webkit.messageHandlers&&"
        "window.webkit.messageHandlers." MSG_HANDLER_NAME "){"
        "window.webkit.messageHandlers." MSG_HANDLER_NAME ".postMessage(v);"
        "return;"
        "}"
        "}catch(e){}"
        "document.title='" CHOICE_PREFIX "'+v;"
        "}"
        "function btn(label,action,kind,cls){"
        "var b=mk('div',"
        "'display:block;width:100%;box-sizing:border-box;min-height:52px;"
        "line-height:52px;margin:0 0 10px 0;padding:0 12px;"
        "border-radius:13px;font-size:19px;"
        "font-weight:600;text-align:center;touch-action:manipulation;'+"
        "(kind===1?'background:#1a73e8;color:#fff;':"
        "(kind===2?'background:#0b8043;color:#fff;':"
        "'background:#f1f3f4;color:#202124;border:1px solid #dadce0;')),label);"
        "b.className=cls;b.setAttribute('role','button');"
        "b.addEventListener('click',function(ev){"
        "ev.preventDefault();ev.stopPropagation();send(action);"
        "},false);"
        "return b;"
        "}"
        "function header(t,back){"
        "var h=mk('div','display:flex;align-items:center;"
        "justify-content:space-between;margin:2px 0 14px 0;');"
        "if(back){var b=mk('div','font-size:17px;color:#1a73e8;"
        "padding:6px 10px;touch-action:manipulation;','闂?闂佸搫顦弲婊堝蓟閵娿儍?);"
        "b.addEventListener('click',function(ev){"
        "ev.preventDefault();ev.stopPropagation();send(back);},false);"
        "h.appendChild(b);}"
        "h.appendChild(mk('div','font-size:21px;font-weight:600;',t));"
        "card.appendChild(h);"
        "}"
        "function sub(t){"
        "card.appendChild(mk('div','font-size:16px;color:#5f6368;"
        "text-align:center;margin:-6px 0 18px 0;',t));"
        "}"
        "function stopCam(){"
        "if(window.__penCamTimer){clearInterval(window.__penCamTimer);"
        "window.__penCamTimer=null;}"
        "}"
        "function show(mode,msg){"
        "stopCam();"
        "while(card.firstChild)card.removeChild(card.firstChild);"
        "if(mode==='menu'){"
        "header('婵犵數鍎戠紞鈧い鏇嗗嫭鍙忛柣鎰惈閻愬﹪鏌涢幘妤€鍠氶弳?);"
        "card.appendChild(btn('闂備胶鎳撻崲鑼矓閸洖鐭?,'camera',1,'pen-choice-camera'));"
        "card.appendChild(btn('濠电偛顕慨瀛橆殽缁嬫５鐟拔熺紒妯哄妳?/ 闂備礁鎼崐绋棵洪敐鍛瀻闁靛繈鍨绘稉宥夋煥濞戞ê顏柛濠勫仱濮婃椽顢曢姀鈺傂ч柣?,'gallery',0,'pen-choice-gallery'));"
        "card.appendChild(btn('闂備礁鎲￠悷锕傛偋濡ゅ啰鐭?,'cancel',0,'pen-choice-cancel'));"
        "}else if(mode==='camera'){"
        "header('闂備胶鎳撻崲鑼矓閸洖鐭楅幖鎼緛缁憋綁鏌涢弴銊ユ珮婵?,'menu');"
        "sub('闂佽娴烽弫鎼佸箠閹捐闂い鏍仦閸嬨劌鈹戦悩宕囶暡婵℃ぜ鍔戦弻娑橆潩椤掍焦宕抽梺绋款儜缂嶄礁鐣峰▎鎴炲鐎规洖娲ㄩ幉顕€姊洪崫鍕偓浠嬶綖婢跺鍨旈柛褎顨嗛崑鍌滄喐鎼达絺鍋撻崹顐ょ煉闁?);"
        "var im=mk('img');"
        "im.style.cssText='display:block;width:100%;aspect-ratio:9/16;"
        "height:auto;max-height:54vh;object-fit:contain;"
        "background:#000;border-radius:12px;';"
        "im.src=BASE+'/preview.jpg?t='+Date.now();"
        "card.appendChild(im);"
        "window.__penCamTimer=setInterval(function(){"
        "var e=document.getElementById('__pen_preview');"
        "if(e)e.src=BASE+'/preview.jpg?t='+Date.now();"
        "},180);"
        "im.id='__pen_preview';"
        "card.appendChild(btn('婵☆偓绲介崯顖炲箠? 闂備胶鎳撻崲鑼矓閸洖鐭?,'capture',2,'pen-choice-capture'));"
        "card.appendChild(btn('闂佸搫顦弲婊堝蓟閵娿儍?,'menu',0,'pen-choice-back'));"
        "}else if(mode==='gallery'){"
        "header('闂備焦鎮堕崕鏌ュ磿瀹曞洩濮?/ 闂備礁鎼崐绋棵洪敐鍛瀻闁靛繈鍨绘稉宥夋煥濞戞ê顏柛?,'menu');"
        "if(!PEN_PHOTOS.length){"
        "sub('闂備胶鍎甸弲婵嬧€﹂崼銉ヨ埞濞寸姴顑嗛悡鍌溾偓鍏夊亾闁告劦浜為搴♀攽閻愭彃顦柛鎾寸箓閿曘垺绗熼埀顒勫箖闄囬ˇ鏉戭熆瑜庨悧鐘诲极瀹ュ懐鏆嗛柛鎰劤濞堟煡姊虹粙璺ㄧ闁绘锕ラ崚濠囧锤濡や礁浜?);"
        "card.appendChild(btn('闂備胶鎳撻崲鑼矓閸洖鐭?,'camera',1,'pen-choice-camera'));"
        "card.appendChild(btn('闂備礁鎲￠悷锕傛偋濡ゅ啰鐭?,'cancel',0,'pen-choice-cancel'));"
        "return;"
        "}"
        "var wrap=mk('div');"
        "wrap.style.cssText='max-height:52vh;overflow-y:auto;"
        "-webkit-overflow-scrolling:touch;margin-bottom:10px;';"
        "var grid=mk('div');"
        "grid.style.cssText='display:flex;flex-wrap:wrap;gap:8px;"
        "justify-content:flex-start;';"
        "var lim=Math.min(PEN_PHOTOS.length,60);"
        "var SEL=[];window.__penSel=SEL;"
        "function toggleCell(k,cell){"
        "var at=SEL.indexOf(k);"
        "if(at>=0)SEL.splice(at,1);else SEL.push(k);"
        "cell.style.outline=(at>=0?'none':'3px solid #1a73e8');"
        "cell.style.outlineOffset='-3px';"
        "var badge=cell.querySelector('.pen-check');"
        "if(badge)badge.style.display=(at>=0?'none':'flex');"
        "var pb=document.getElementById('__pen_pickmany');"
        "if(pb){pb.textContent='濠电偠鎻紞鈧繛澶嬫礋瀵偊濡舵径濠勵吋闂侀€炲苯澧撮柡?('+SEL.length+')';"
        "pb.style.opacity=SEL.length?'1':'0.45';"
        "pb.style.pointerEvents=SEL.length?'auto':'none';}"
        "}"
        "for(var i=0;i<lim;i++){"
        "var p=PEN_PHOTOS[i];"
        "var cell=mk('div');"
        "cell.className='pen-gallery-cell';"
        "cell.style.cssText='position:relative;width:30%;box-sizing:border-box;"
        "border-radius:10px;overflow:hidden;background:#f1f3f4;"
        "touch-action:manipulation;';"
        "var t=mk('img');"
        "t.style.cssText='display:block;width:100%;height:72px;"
        "object-fit:cover;background:#ddd;';"
        "t.src=BASE+'/thumb/'+i+'.jpg?t='+PEN_PHOTOS[i].m;"
        "var nm=mk('div',"
        "'font-size:11px;line-height:16px;padding:2px 4px;"
        "white-space:nowrap;overflow:hidden;text-overflow:ellipsis;',p.n);"
        "cell.appendChild(t);cell.appendChild(nm);"
        "if(MULTI){"
        "var badge=mk('div','position:absolute;right:4px;top:4px;"
        "width:22px;height:22px;border-radius:11px;background:#1a73e8;"
        "color:#fff;font-size:15px;line-height:22px;text-align:center;"
        "display:none;box-shadow:0 1px 4px rgba(0,0,0,.4);','闂?);"
        "badge.className='pen-check';cell.appendChild(badge);"
        "}"
        "cell.addEventListener('click',function(k){"
        "return function(ev){ev.preventDefault();ev.stopPropagation();"
        "if(MULTI){toggleCell(k,this);}else{send('preview:'+k);}};}(i),false);"
        "grid.appendChild(cell);"
        "}"
        "wrap.appendChild(grid);"
        "card.appendChild(wrap);"
        "if(PEN_PHOTOS.length>lim){"
        "card.appendChild(mk('div',"
        "'font-size:12px;color:#5f6368;text-align:center;margin:0 0 8px 0;',"
        "'濠电偛顕慨鎾箠韫囨拹鐔稿緞瀹€鈧惌鍡涙煟閹寸倖鎴炵濮椻偓瀵?0闁诲孩顔栭崰姘垔鐎靛憡顫曟繝闈涱儏缁€?+PEN_PHOTOS.length+'闁?));"
        "}"
        "if(MULTI){"
        "var pb=mk('div','display:block;width:100%;box-sizing:border-box;"
        "min-height:52px;line-height:52px;margin:0 0 10px 0;padding:0 12px;"
        "border-radius:13px;font-size:19px;font-weight:600;text-align:center;"
        "touch-action:manipulation;background:#1a73e8;color:#fff;',"
        "'濠电偠鎻紞鈧繛澶嬫礋瀵偊濡舵径濠勵吋闂侀€炲苯澧撮柡?(0)');"
        "pb.className='pen-choice-pickmany';pb.id='__pen_pickmany';"
        "pb.setAttribute('role','button');"
        "pb.style.opacity='0.45';pb.style.pointerEvents='none';"
        "pb.addEventListener('click',function(ev){"
        "ev.preventDefault();ev.stopPropagation();"
        "if(SEL.length)send('pickmany:'+SEL.join(','));"
        "},false);"
        "card.appendChild(pb);"
        "}"
        "card.appendChild(btn('闂備礁鎲￠悷锕傛偋濡ゅ啰鐭?,'cancel',0,'pen-choice-cancel'));"
        "}else if(mode==='preview'){"
        "var idx=parseInt(msg||'0',10)||0;"
        "var p=PEN_PHOTOS[idx];"
        "header(p?(p.n||'闂備焦鎮堕崕杈ㄦ櫠閼恒儲娅犻柡宥庣厜缁憋綁鏌涢弴銊ユ珮婵?):'闂備焦鎮堕崕杈ㄦ櫠閼恒儲娅犻柡宥庣厜缁憋綁鏌涢弴銊ユ珮婵?,'gallery');"
        "var big=mk('img');"
        "big.style.cssText='display:block;width:100%;max-height:54vh;"
        "object-fit:contain;background:#000;border-radius:12px;';"
        "big.src=BASE+'/photo/'+idx+'?t='+Date.now();"
        "card.appendChild(big);"
        "card.appendChild(btn('濠电偠鎻紞鈧繛澶嬫礋瀵偊濡堕崱妯规唉濠电偛妫楃换鎺楁倷?,'pick:'+idx,1,'pen-choice-pick'));"
        "card.appendChild(btn('闂佸搫顦弲婊堝蓟閵娿儍娲冀椤撶偟鍊為梺璇″瀻閸涱喚娈?,'gallery',0,'pen-choice-back'));"
        "}else if(mode==='busy'){"
        "header('婵犳鍠楃换鎰緤閽樺鑰挎い蹇撶墕缁狀垳鈧箍鍎卞ú銈咁嚕妤ｅ啯鐓?);"
        "sub('闂佽崵濮村ú鈺併€掗崷顓熷床婵娉涚粻鏉棵归敐鍫燁仩闁瑰啿顦靛Λ鍛搭敆婢跺﹣绨介柤鎸庣懇閹?);"
        "}else if(mode==='error'){"
        "header('闂備胶鎳撻崲鑼矓閸洖鐭楅幖娣灩缁剁偤寮堕崼顐函鐞?);"
        "sub(msg||'闂佽崵濮村ú銊╁礂濮椻偓瀹曟娊宕妷锕€鐝?);"
        "card.appendChild(btn('闂傚倷鐒﹁ぐ鍐矓閻戣姤鍎?,'retry',1,'pen-choice-retry'));"
        "card.appendChild(btn('濠电偛顕慨瀛橆殽缁嬫５鐟拔熺紒妯哄妳闂佺懓澧介崕鐢稿磻閹炬潙绶為悗锝庝憾娴?,'gallery',0,'pen-choice-gallery'));"
        "card.appendChild(btn('闂備礁鎲￠悷锕傛偋濡ゅ啰鐭?,'cancel',0,'pen-choice-cancel'));"
        "}else if(mode==='empty'){"
        "header('闂備胶鍎甸弲婵嬧€﹂崼銉ヨ埞濞寸姴顑嗛悡鍌溾偓鍏夊亾闁告劦浜為搴♀攽閻愭彃顦柛鎾寸箓閿曘垺绗熼埀顒勫箖闄囬ˇ鏉戭熆?);"
        "sub('闂備胶顭堢换鎰版偋婵犲啫鍨旈柟绋挎捣閳绘棃鏌嶈閸撴瑩顢氶敐澶嬪亹闁告瑥顦崜?);"
        "card.appendChild(btn('闂備胶鎳撻崲鑼矓閸洖鐭?,'camera',1,'pen-choice-camera'));"
        "card.appendChild(btn('闂備礁鎲￠悷锕傛偋濡ゅ啰鐭?,'cancel',0,'pen-choice-cancel'));"
        "}"
        "}"
        "function hide(){"
        "stopCam();"
        "var r=document.getElementById(ID);"
        "if(r&&r.parentNode)r.parentNode.removeChild(r);"
        "try{document.title=window.__penOrigTitle||'';}catch(e){}"
        "}"
        "window.__penChooser={show:show,hide:hide,stopCam:stopCam,"
        "count:";

    static const char tail[] =
        "window.__penOk=1;"
        "show('menu');"
        "})();";

    char *result;
    size_t cap = sizeof(head) + sizeof(tail) + 8192;
    int i;

    result = malloc(cap);
    if (!result)
        return 0;

    snprintf(result, cap, "%s%d};var MULTI=%d;var PEN_PHOTOS=[",
             head, gallery_count, chooser.multiple ? 1 : 0);
    for (i = 0; i < gallery_count; i++) {
        char *n = js_quote(gallery_name[i]);
        if (i)
            strcat(result, ",");
        snprintf(result + strlen(result), cap - strlen(result),
                 "{\"n\":%s,\"m\":%ld}", n ? n : "''",
                 photo_mtime[i]);
        free(n);
    }
    strcat(result, "];");
    strcat(result, tail);
    return result;
}

static const char JS_HIDE[] =
"window.__penChooser&&window.__penChooser.hide();";

static void on_eval_done(void *source, GAsyncResult *res, void *data)
{
    void *value;
    char *text = 0;

    (void)data;
    if (!real_eval_finish || !source || !res)
        return;

    value = real_eval_finish((WebKitWebView *)source, res, 0);
    if (value && real_jsc_to_string)
        text = real_jsc_to_string((JSCValue *)value);
    log_msg("eval done: %s", text ? text : "(no value/error)");
    if (text && real_free)
        real_free(text);
    if (value && real_object_unref)
        real_object_unref(value);
}

#ifdef PEN_TEST_URL_HOOK
static void on_probe_done(void *source, GAsyncResult *res, void *data)
{
    void *value;
    char *text = 0;

    (void)data;
    if (real_eval_finish && source && res) {
        value = real_eval_finish((WebKitWebView *)source, res, 0);
        if (value && real_jsc_to_string)
            text = real_jsc_to_string((JSCValue *)value);
        log_msg("probe: %s", text ? text : "(no value)");
        if (text && real_free)
            real_free(text);
        if (value && real_object_unref)
            real_object_unref(value);
    }
    if (source && real_object_unref)
        real_object_unref(source);
}

static gboolean probe_timeout(void *data)
{
    WebKitWebView *view = (WebKitWebView *)data;
    static const char probe_js[] =
        "(function(){var i=document.querySelector('input[type=file]');"
        "return 'href='+location.href+' title='+document.title+"
        "' ready='+document.readyState+"
        "' input='+(i?'yes':'no')+"
        "' overlay='+(document.getElementById('__pen_chooser')?'yes':'no')+"
        "' body='+((document.body&&document.body.innerText)||'').slice(0,160);})()";

    log_msg("probe timeout fired view=%p eval=%p", (void *)view,
            (void *)real_eval_js);
    if (real_eval_js && view) {
        real_eval_js(view, probe_js, -1, 0, 0, 0, on_probe_done, 0);
    } else if (real_object_unref) {
        real_object_unref(view);
    }
    return 0;
}

static void schedule_probe(WebKitWebView *view, guint ms)
{
    log_msg("schedule probe %u ms timeout_add=%p ref=%p", ms,
            (void *)real_timeout_add, (void *)real_object_ref);
    if (real_timeout_add && real_object_ref && view)
        real_timeout_add(ms, probe_timeout, real_object_ref(view));
}
#endif

/* ------------------------------------------------------------------ */
/* Local HTTP server for thumbnails / preview / gallery images          */
/* ------------------------------------------------------------------ */

static void http_send_file(int fd, const char *path, const char *type)
{
    char buf[8192];
    struct stat st;
    int src, n;
    off_t off = 0;

    src = open(path, O_RDONLY);
    if (src < 0 || fstat(src, &st) != 0 || st.st_size <= 0) {
        const char *not_found =
            "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n";
        if (src >= 0)
            close(src);
        (void)write(fd, not_found, strlen(not_found));
        return;
    }

    n = snprintf(buf, sizeof(buf),
                 "HTTP/1.1 200 OK\r\n"
                 "Content-Type: %s\r\n"
                 "Content-Length: %ld\r\n"
                 "Cache-Control: no-store\r\n"
                 "Connection: close\r\n\r\n",
                 type, (long)st.st_size);
    if (n > 0)
        (void)write(fd, buf, (size_t)n);

    while (off < st.st_size) {
        ssize_t got = read(src, buf, sizeof(buf));
        if (got <= 0)
            break;
        (void)write(fd, buf, (size_t)got);
        off += got;
    }
    close(src);
}

static unsigned int thumb_key(const char *s)
{
    unsigned int h = 2166136261u;

    while (s && *s) {
        h ^= (unsigned char)*s++;
        h *= 16777619u;
    }
    return h;
}

static void http_ensure_thumb(int idx, char *out, size_t out_len)
{
    struct stat st, source;
    char src[1024];
    char tmp[512];
    pid_t pid;

    snprintf(out, out_len, "%s/missing.jpg", THUMB_DIR);

    pthread_mutex_lock(&gallery_lock);
    if (idx < 0 || idx >= gallery_count || !gallery_path[idx][0]) {
        pthread_mutex_unlock(&gallery_lock);
        return;
    }
    snprintf(src, sizeof(src), "%s", gallery_path[idx]);
    pthread_mutex_unlock(&gallery_lock);

    /* Key the cache by source path instead of list index: a fresh capture
       shifts every index, which used to serve a stale thumbnail. Also refresh
       when the source is newer than the cached copy. */
    snprintf(out, out_len, "%s/%08x.jpg", THUMB_DIR, thumb_key(src));

    if (stat(out, &st) == 0 && st.st_size > 0 &&
        stat(src, &source) == 0 && source.st_size > 0 &&
        st.st_mtime >= source.st_mtime)
        return;

    mkdir(THUMB_DIR, 0777);
    snprintf(tmp, sizeof(tmp), "%s.tmp.%d", out, (int)getpid());
    pid = fork();
    if (pid == 0) {
        execl(PREVIEW_HELPER, "pen_preview", "thumb", src, tmp, "240",
              (char *)0);
        _exit(127);
    }
    if (pid > 0)
        waitpid(pid, 0, 0);
    if (stat(tmp, &st) == 0 && st.st_size > 0)
        rename(tmp, out);
    else
        unlink(tmp);
}

static void http_handle(int fd)
{
    char req[2048];
    char path[512];
    ssize_t n;
    int i = 0;

    n = read(fd, req, sizeof(req) - 1);
    if (n <= 0) {
        close(fd);
        return;
    }
    req[n] = 0;
    if (strncmp(req, "GET ", 4) != 0) {
        const char *bad = "HTTP/1.1 405 Method Not Allowed\r\n\r\n";
        (void)write(fd, bad, strlen(bad));
        close(fd);
        return;
    }
    n = 0;
    while (req[4 + i] && req[4 + i] != ' ' && req[4 + i] != '\r' &&
           n < (ssize_t)sizeof(path) - 1) {
        path[n++] = req[4 + i++];
    }
    path[n] = 0;

    if (strncmp(path, "/preview.jpg", 12) == 0) {
        http_send_file(fd, PREVIEW_FILE, "image/jpeg");
    } else if (strncmp(path, "/test.html", 10) == 0) {
        http_send_file(fd, "/userdisk/pen_test.html", "text/html; charset=utf-8");
    } else if (strncmp(path, "/thumb/", 7) == 0) {
        char out[512];
        int idx = atoi(path + 7);
        http_ensure_thumb(idx, out, sizeof(out));
        http_send_file(fd, out, "image/jpeg");
    } else if (strncmp(path, "/photo/", 7) == 0) {
        char p[1024] = "";
        int idx = atoi(path + 7);
        pthread_mutex_lock(&gallery_lock);
        if (idx >= 0 && idx < gallery_count)
            snprintf(p, sizeof(p), "%s", gallery_path[idx]);
        pthread_mutex_unlock(&gallery_lock);
        http_send_file(fd, p, "image/jpeg");
    } else {
        const char *ok = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n";
        (void)write(fd, ok, strlen(ok));
    }
    close(fd);
}

static void *http_thread(void *arg)
{
    int srv, one = 1;
    struct sockaddr_in addr;

    (void)arg;
    srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0)
        return 0;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(HTTP_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        log_msg("http bind %d failed: %s", HTTP_PORT, strerror(errno));
        close(srv);
        return 0;
    }
    listen(srv, 8);
    log_msg("http server ready on %s", HTTP_BASE);

    for (;;) {
        int c = accept(srv, 0, 0);
        if (c < 0)
            continue;
        http_handle(c);
    }
    return 0;
}

static void start_http_server(void)
{
    static int started = 0;
    pthread_t tid;

    if (started)
        return;
    started = 1;
    if (pthread_create(&tid, 0, http_thread, 0) != 0)
        log_msg("http thread failed");
    else
        pthread_detach(tid);
}

/* ------------------------------------------------------------------ */
/* Keyboard active guard: swallow touches while the keyboard is up      */
/* ------------------------------------------------------------------ */

static int keyboard_active(void)
{
    const char *dir = getenv("WPE_KEYBOARD_DIR");
    char reqdir[512];
    DIR *d;
    struct dirent *e;

    if (!dir || !*dir)
        return 0;
    /* The bridge keeps backend.json and empty requests/ at all times; only a
       file inside requests/ means a keyboard session is actually open. */
    snprintf(reqdir, sizeof(reqdir), "%s/requests", dir);
    d = opendir(reqdir);
    if (!d)
        return 0;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        closedir(d);
        return 1;
    }
    closedir(d);
    return 0;
}

static int fd_is_input_device(int fd)
{
    char link[64];
    char target[256];
    ssize_t n;

    snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
    n = readlink(link, target, sizeof(target) - 1);
    if (n <= 0)
        return 0;
    target[n] = 0;
    return strstr(target, "/dev/input/event") != 0;
}

/* Optional test hook: touch /userdisk/pen-upload.probe to click a file input. */
static gboolean chooser_probe_timeout(void *data)
{
    WebKitWebView *view = (WebKitWebView *)data;
    static const char js[] =
        "(function(){var i=document.querySelector('input[type=file]');"
        "if(!i){try{window.webkit.messageHandlers.penchooser.postMessage"
        "('probe:no-file-input');}catch(e){}return;}"
        "try{i.click();window.webkit.messageHandlers.penchooser.postMessage"
        "('probe:clicked');}catch(e){"
        "window.webkit.messageHandlers.penchooser.postMessage"
        "('probe:error:'+e);}})();";
    char cmd[256] = "";
    int fd;
    ssize_t n;

    if (view)
        portal_pump(view);

    /* While the login page is open, poll until the network is usable so we
       can return to the original page. */
    if (portal_active) {
        if (time(NULL) > portal_active_until)
            portal_active = 0;
        else
            start_portal_probe();
    }

    fd = open("/userdisk/pen-upload.probe", O_RDONLY);
    if (fd >= 0) {
        n = read(fd, cmd, sizeof(cmd) - 1);
        close(fd);
        if (n > 0)
            cmd[n] = 0;
        unlink("/userdisk/pen-upload.probe");
    } else {
        return 1;
    }

    if (!strncmp(cmd, "focus", 5)) {
        static const char script[] =
            "(function(){var e=document.querySelector('textarea,input');"
            "if(!e){try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('focus:none');}catch(x){}return;}"
            "try{e.focus();e.dispatchEvent(new Event('focusin',{bubbles:true}));"
            "window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('focus:'+e.tagName);}catch(x){}})();";
        log_msg("probe focus");
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else if (!strncmp(cmd, "inputs", 6)) {
        static const char script[] =
            "(function(){var out=[];var es=document.querySelectorAll("
            "'input,textarea,[contenteditable=true]');"
            "for(var i=0;i<es.length&&i<20;i++){var e=es[i];"
            "var r=e.getBoundingClientRect();"
            "out.push([e.tagName,(e.type||''),Math.round(r.left),"
            "Math.round(r.top),Math.round(r.width),Math.round(r.height)]);}"
            "try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('inputs:'+JSON.stringify(out));}catch(e){}})();";
        log_msg("probe inputs");
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else if (!strncmp(cmd, "listen", 6)) {
        static const char script[] =
            "(function(){if(window.__penClickLog)return;window.__penClickLog=1;"
            "document.addEventListener('click',function(ev){"
            "try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('pageclick:'+Math.round(ev.clientX)+','+"
            "Math.round(ev.clientY)+','+(ev.target&&ev.target.tagName));}"
            "catch(e){}},true);})();";
        log_msg("probe listen");
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else if (!strncmp(cmd, "singletest", 10)) {
        static const char script[] =
            "(function(){var i=document.querySelector('input[type=file]');"
            "if(!i){try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('probe:no-file-input');}catch(e){}return;}"
            "i.multiple=false;"
            "i.addEventListener('change',function(){var n=[];"
            "for(var k=0;k<i.files.length;k++)n.push(i.files[k].name);"
            "try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('change:'+n.length+':'+n.join('|'));}catch(e){}});"
            "i.click();"
            "try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('probe:single-clicked');}catch(e){}})();";
        log_msg("probe singletest");
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else if (!strncmp(cmd, "files", 5)) {
        static const char script[] =
            "(function(){var i=document.querySelector('input[type=file]');"
            "var n=[];if(i&&i.files)for(var k=0;k<i.files.length;k++)"
            "n.push(i.files[k].name);"
            "try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('files:'+n.length+':'+n.join('|'));}catch(e){}})();";
        log_msg("probe files");
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else if (!strncmp(cmd, "multitest", 9)) {
        static const char script[] =
            "(function(){var i=document.querySelector('input[type=file]');"
            "if(!i){try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('probe:no-file-input');}catch(e){}return;}"
            "i.multiple=true;"
            "i.addEventListener('change',function(){var n=[];"
            "for(var k=0;k<i.files.length;k++)n.push(i.files[k].name);"
            "try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('change:'+n.length+':'+n.join('|'));}catch(e){}});"
            "try{i.click();window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('probe:multi-clicked');}catch(e){"
            "window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('probe:multi-error:'+e);}})();";
        log_msg("probe multitest");
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else if (!strncmp(cmd, "geom", 4)) {
        static const char script[] =
            "(function(){function R(e){if(!e)return null;var r=e.getBoundingClientRect();"
            "return [Math.round(r.left),Math.round(r.top),Math.round(r.width),Math.round(r.height)];}"
            "var c=document.getElementById('__pen_chooser');"
            "var card=c?c.firstChild:null;"
            "var im=document.getElementById('__pen_preview');"
            "var bs=[];var all=c?c.querySelectorAll('[role=button]'):[];"
            "for(var i=0;i<all.length;i++)bs.push([all[i].textContent||'',R(all[i])]);"
            "var out={w:innerWidth,h:innerHeight,rot:screen.orientation?screen.orientation.angle:-1,"
            "inj:window.__penInj||0,ok:window.__penOk||0,"
            "fn:!!window.__penChooser,ovl:!!window.__penOvl,"
            "html:(document.documentElement?document.documentElement.outerHTML.length:-1),"
            "card:R(card),img:R(im),nat:im?[im.naturalWidth,im.naturalHeight]:null,"
            "buttons:bs,scroll:card?[card.scrollHeight,card.clientHeight]:null,"
            "sel:window.__penSel?window.__penSel.length:-1,dpr:devicePixelRatio};"
            "try{window.webkit.messageHandlers." MSG_HANDLER_NAME
            ".postMessage('geom:'+JSON.stringify(out));}catch(e){}})();";
        log_msg("probe geometry");
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else if (!strncmp(cmd, "ttltest", 7)) {
        /* Diagnostic: queue a throw-away file with a 10s deadline so the
           auto-delete thread can be checked without waiting the full TTL. */
        char path[160];
        int fd;

        snprintf(path, sizeof(path), "%s/PEN_TTLTEST_%ld.jpg", PHOTO_DIR_1,
                 (long)time(NULL));
        fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0644);
        if (fd >= 0) {
            if (write(fd, "x", 1) < 0) {
                /* ignore */
            }
            close(fd);
        }
        start_pending_thread();
        pending_add(path);
        pthread_mutex_lock(&pending_lock);
        if (pending_count > 0 &&
            !strcmp(pending_path[pending_count - 1], path))
            pending_at[pending_count - 1] =
                time(NULL) - (pen_photo_ttl() - 10);
        pthread_mutex_unlock(&pending_lock);
        log_msg("ttl test queued (10s): %s", path);
    } else if (!strncmp(cmd, "click:", 6)) {        char script[512];
        char *sel = js_quote(cmd + 6);
        log_msg("probe click %s", cmd + 6);
        snprintf(script, sizeof(script),
                 "(function(){var e=document.querySelector(%s);"
                 "if(e){e.click();}else{try{window.webkit.messageHandlers."
                 MSG_HANDLER_NAME ".postMessage('probe:missing');}catch(x){}}})();",
                 sel ? sel : "''");
        free(sel);
        if (view && real_eval_js)
            real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
    } else {
        log_msg("probe file found, clicking file input");
        if (view && real_eval_js)
            real_eval_js(view, js, -1, 0, 0, 0, on_eval_done, 0);
    }
    /* Timer repeats with the same ref; never unref here. */
    return 1; /* keep polling so the probe can be armed at any time */
}

/* Periodic no-op style change keeps the compositor producing frames. */
static gboolean repaint_tick(void *data)
{
    static const char js[] =
        "(function(){var e=document.getElementById('__pen_tick');"
        "if(!e&&document.documentElement){e=document.createElement('i');"
        "e.id='__pen_tick';e.style.cssText='position:fixed;left:-20px;"
        "top:-20px;width:1px;height:1px;pointer-events:none';"
        "document.documentElement.appendChild(e);}"
        "if(e&&e.style)e.style.opacity=(e.style.opacity==='0.01'?'0.02':'0.01');"
        "})();";
    WebKitWebView *view = (WebKitWebView *)data;

    if (view && real_eval_js)
        real_eval_js(view, js, -1, 0, 0, 0, on_eval_done, 0);
    return 1; /* keep the timer */
}

static void eval_js(WebKitWebView *view, const char *script)
{
    if (!real_eval_js || !view || !script)
        return;
    real_eval_js(view, script, -1, 0, 0, 0, on_eval_done, 0);
}

static void stop_capture(void)
{
    if (chooser.timeout_id) {
        if (real_source_remove)
            real_source_remove(chooser.timeout_id);
        chooser.timeout_id = 0;
    }
    if (chooser.pid > 0) {
        kill(chooser.pid, SIGKILL);
        chooser.pid = 0;
    }
    chooser.busy = 0;
}

static void stop_preview(void)
{
    if (chooser.preview_pid > 0) {
        kill(chooser.preview_pid, SIGKILL);
        chooser.preview_pid = 0;
        log_msg("preview stopped");
    }
    unlink(PREVIEW_FILE);
}

/* A browser restart can leave an orphan preview holding /dev/video30. */
static void kill_stale_previews(void)
{
    DIR *d = opendir("/proc");
    struct dirent *e;

    if (!d)
        return;
    while ((e = readdir(d)) != NULL) {
        char path[256];
        char comm[64] = "";
        int fd, pid;
        ssize_t n;

        if (e->d_name[0] < '0' || e->d_name[0] > '9')
            continue;
        pid = atoi(e->d_name);
        if (pid <= 0 || pid == (int)getpid() || pid == chooser.preview_pid)
            continue;
        snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
        fd = open(path, O_RDONLY);
        if (fd < 0)
            continue;
        n = read(fd, comm, sizeof(comm) - 1);
        close(fd);
        if (n > 0) {
            comm[n] = 0;
            if (!strncmp(comm, "pen_preview", 11)) {
                kill(pid, SIGKILL);
                log_msg("killed stale preview %d", pid);
            }
        }
    }
    closedir(d);
}

static void start_preview(void)
{
    char *argv[4];
    GPid pid = 0;
    gboolean ok = 0;

    if (!chooser.req || chooser.preview_pid > 0)
        return;

    unlink(PREVIEW_FILE);
    argv[0] = (char *)PREVIEW_HELPER;
    argv[1] = (char *)"preview";
    argv[2] = (char *)PREVIEW_FILE;
    argv[3] = 0;

    if (real_spawn_async)
        ok = real_spawn_async(0, argv, 0, SPAWN_FLAGS_DO_NOT_REAP,
                              0, 0, &pid, 0);
    if (!ok || pid <= 0) {
        log_msg("spawn %s failed", PREVIEW_HELPER);
        if (chooser.view)
            eval_js(chooser.view,
                    "window.__penChooser&&window.__penChooser.show('error','闂備礁鎼崯鐗堟叏閻㈠灚鍏滈柛顐ｆ礀鐟欙附銇勯弽銊ㄥ鐞氱喖姊洪悜鈺傛珔闁规祴鈧枼鏀﹂柍褜鍓欒灋闁哄鐏濋顒併亜?)");
        return;
    }
    chooser.preview_pid = pid;
    log_msg("preview pid=%d", (int)pid);
}

static void finish_cancel(void);

static void finish_select(const char *path)
{
    WebKitFileChooserRequest *req = chooser.req;
    WebKitWebView *view = chooser.view;
    const char *files[2];

    if (!req)
        return;

    chooser.req = 0;
    chooser.view = 0;
    chooser.active = 0;
    stop_capture();
    stop_preview();

    if (view)
        eval_js(view, JS_HIDE);

    files[0] = path;
    files[1] = 0;
    if (real_select_files)
        real_select_files(req, files);
    else if (real_cancel_request)
        real_cancel_request(req);
    log_msg("selected: %s", path);

    if (real_object_unref) {
        real_object_unref(req);
        if (view)
            real_object_unref(view);
    }
}

static void finish_select_many(const char *csv)
{
    WebKitFileChooserRequest *req = chooser.req;
    WebKitWebView *view = chooser.view;
    const char *files[MAX_GALLERY + 1];
    int count = 0;
    const char *p = csv;

    if (!req)
        return;

    while (p && *p && count < MAX_GALLERY) {
        char *end = 0;
        long idx = strtol(p, &end, 10);
        if (end == p)
            break;
        if (idx >= 0 && idx < gallery_count && gallery_path[idx][0])
            files[count++] = gallery_path[idx];
        if (*end != ',')
            break;
        p = end + 1;
    }
    if (count <= 0) {
        log_msg("pickmany: no valid indices (%s)", csv ? csv : "");
        return;
    }
    files[count] = 0;

    chooser.req = 0;
    chooser.view = 0;
    chooser.active = 0;
    stop_capture();
    stop_preview();

    if (view)
        eval_js(view, JS_HIDE);

    if (real_select_files)
        real_select_files(req, files);
    else if (real_cancel_request)
        real_cancel_request(req);

    log_msg("selected %d files (multiple)", count);
    if (real_object_unref) {
        real_object_unref(req);
        if (view)
            real_object_unref(view);
    }
}

static void finish_cancel(void)
{
    WebKitFileChooserRequest *req = chooser.req;
    WebKitWebView *view = chooser.view;

    if (!req)
        return;

    chooser.req = 0;
    chooser.view = 0;
    chooser.active = 0;
    stop_capture();
    stop_preview();

    if (view)
        eval_js(view, JS_HIDE);
    if (real_cancel_request)
        real_cancel_request(req);
    log_msg("cancelled by user");

    if (real_object_unref) {
        real_object_unref(req);
        if (view)
            real_object_unref(view);
    }
}

static void abort_pending(const char *reason, int hide)
{
    if (hide && chooser.view)
        eval_js(chooser.view, JS_HIDE);
    stop_capture();
    stop_preview();

    if (chooser.req) {
        if (real_cancel_request)
            real_cancel_request(chooser.req);
        if (real_object_unref)
            real_object_unref(chooser.req);
        chooser.req = 0;
    }
    if (chooser.view) {
        if (real_object_unref)
            real_object_unref(chooser.view);
        chooser.view = 0;
    }
    chooser.active = 0;
    log_msg("abort pending (%s)", reason ? reason : "");
}

/* ------------------------------------------------------------------ */
/* Capture                                                            */
/* ------------------------------------------------------------------ */

static void make_photo_path(char *out, size_t out_len)
{
    struct timespec ts;
    struct tm tm;
    static unsigned counter = 0;
    unsigned ms;

    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    ms = (unsigned)(ts.tv_nsec / 1000000);
    counter++;

    snprintf(out, out_len,
             PHOTO_DIR_1 "/PEN_%04d%02d%02d_%02d%02d%02d_%03u_%u.jpg",
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
             tm.tm_hour, tm.tm_min, tm.tm_sec, ms, counter % 1000);
}

static void on_child_exit(GPid pid, gint status, void *data);

static void start_capture(void)
{
    char path[512];
    char *argv[3];
    GPid pid = 0;
    gboolean ok;

    if (!chooser.req || chooser.busy)
        return;

    stop_preview();
    chooser.busy = 1;
    make_photo_path(path, sizeof(path));
    snprintf(chooser.path, sizeof(chooser.path), "%s", path);

    eval_js(chooser.view, "window.__penChooser&&window.__penChooser.show('busy')");
    log_msg("capture start: %s", path);

    argv[0] = (char *)PHOTO_HELPER;
    argv[1] = path;
    argv[2] = 0;

    ok = 0;
    if (real_spawn_async)
        ok = real_spawn_async(0, argv, 0, SPAWN_FLAGS_DO_NOT_REAP,
                              0, 0, &pid, 0);

    if (!ok || pid <= 0) {
        log_msg("spawn %s failed", PHOTO_HELPER);
        chooser.busy = 0;
        eval_js(chooser.view,
                "window.__penChooser&&window.__penChooser.show('error','闂備礁鎼崯鐗堟叏閻㈠灚鍏滈柛顐ｆ礀鐟欙附銇勯弽銊ㄥ鐞氱喖姊洪悜鈺傛珔闁规祴鈧枼鏀﹂柍?)");
        return;
    }

    chooser.pid = pid;
    log_msg("capture pid=%d", (int)pid);

    if (real_child_watch_add)
        real_child_watch_add(pid, on_child_exit, 0);
    if (real_timeout_add)
        chooser.timeout_id = real_timeout_add(20000, on_capture_timeout, 0);
}

static gboolean on_capture_timeout(void *data)
{
    (void)data;
    chooser.timeout_id = 0;

    if (chooser.pid > 0) {
        log_msg("capture timeout, killing %d", (int)chooser.pid);
        kill(chooser.pid, SIGKILL);
        chooser.pid = 0;
    }
    chooser.busy = 0;

    if (chooser.req && chooser.view)
        eval_js(chooser.view,
                "window.__penChooser&&window.__penChooser.show('error','闂備胶鎳撻崲鑼矓閸洖鐭楅幖杈剧稻閹儵鏌涘☉鍗炴灍妞?)");
    return 0; /* G_SOURCE_REMOVE */
}

static void on_child_exit(GPid pid, gint status, void *data)
{
    struct stat st;

    (void)data;

    if (chooser.timeout_id) {
        if (real_source_remove)
            real_source_remove(chooser.timeout_id);
        chooser.timeout_id = 0;
    }

    if ((int)pid != (int)chooser.pid) {
        if (debug_enabled())
            log_msg("stale child %d ignored", (int)pid);
        return;
    }
    chooser.pid = 0;
    chooser.busy = 0;

    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        if (stat(chooser.path, &st) == 0 && st.st_size > 0) {
            log_msg("capture ok: %s (%ld bytes)", chooser.path,
                    (long)st.st_size);
            start_pending_thread();
            pending_add(chooser.path);
            finish_select(chooser.path);
            return;
        }
        log_msg("capture wrote no file: %s", chooser.path);
    } else {
        log_msg("capture failed status=0x%x", (unsigned)status);
    }

    if (chooser.req && chooser.view)
        eval_js(chooser.view,
                "window.__penChooser&&window.__penChooser.show('error','闂備礁鎼悧婊勭閿濆绀傛慨妞诲亾闁圭偨鍨归悾锟犲级鐠恒劍鍋ч梻浣哄劦閺呮盯骞夐垾鏂ユ敠闁逞屽墴閺岋綁濮€閻欌偓閻撳吋绻?)");
}

/* ------------------------------------------------------------------ */
/* Choice dispatch                                                    */
/* ------------------------------------------------------------------ */

static void finish_with_gallery(void)
{
    char path[1024];
    int used = pick_photo(next_index, path, sizeof(path));

    if (used < 0) {
        log_msg("gallery is empty");
        if (chooser.view)
            eval_js(chooser.view,
                    "window.__penChooser&&window.__penChooser.show('empty')");
        return;
    }

    next_index = used + 1;
    log_msg("gallery pick #%d: %s", used + 1, path);
    finish_select(path);
}

static void build_gallery_snapshot(void)
{
    int count = collect_photos();
    int i;

    pthread_mutex_lock(&gallery_lock);
    gallery_count = 0;
    for (i = 0; i < count && i < MAX_GALLERY; i++) {
        const char *base = strrchr(photo_path[i], '/');
        base = base ? base + 1 : photo_path[i];
        snprintf(gallery_path[i], sizeof(gallery_path[i]), "%s", photo_path[i]);
        snprintf(gallery_name[i], sizeof(gallery_name[i]), "%.60s", base);
        gallery_count++;
    }
    pthread_mutex_unlock(&gallery_lock);
    log_msg("gallery snapshot: %d photos", gallery_count);
}

static void show_mode(const char *mode, const char *arg)
{
    char *q;
    char *m;
    char script[1024];

    if (!chooser.view)
        return;
    q = js_quote(arg ? arg : "");
    m = js_quote(mode ? mode : "menu");
    snprintf(script, sizeof(script),
             "window.__penChooser&&window.__penChooser.show(%s,%s);",
             m ? m : "''", q ? q : "''");
    free(m);
    free(q);
    eval_js(chooser.view, script);
}

static void handle_choice(const char *choice)
{
    if (!chooser.req) {
        log_msg("choice '%s' with no pending request", choice ? choice : "");
        return;
    }
    if (!choice)
        return;

    if (!strcmp(choice, "camera")) {
        show_mode("camera", 0);
        start_preview();
    } else if (!strcmp(choice, "capture")) {
        start_capture();
    } else if (!strcmp(choice, "retry")) {
        start_capture();
    } else if (!strcmp(choice, "gallery")) {
        stop_preview();
        build_gallery_snapshot();
        show_mode("gallery", 0);
    } else if (!strncmp(choice, "preview:", 8)) {
        show_mode("preview", choice + 8);
    } else if (!strncmp(choice, "pickmany:", 9)) {
        finish_select_many(choice + 9);
    } else if (!strncmp(choice, "pick:", 5)) {
        int idx = atoi(choice + 5);
        char path[1024] = "";

        pthread_mutex_lock(&gallery_lock);
        if (idx >= 0 && idx < gallery_count)
            snprintf(path, sizeof(path), "%s", gallery_path[idx]);
        pthread_mutex_unlock(&gallery_lock);

        if (path[0])
            finish_select(path);
        else
            log_msg("pick invalid index %d", idx);
    } else if (!strcmp(choice, "menu")) {
        stop_preview();
        show_mode("menu", 0);
    } else if (!strcmp(choice, "cancel")) {
        finish_cancel();
    } else {
        log_msg("unknown choice '%s'", choice);
    }
}

static void on_script_message(WebKitUserContentManager *ucm, JSCValue *value,
                              void *data)
{
    char *text;

    (void)ucm;
    (void)data;

    if (!real_jsc_to_string || !value)
        return;

    text = real_jsc_to_string(value);
    if (!text)
        return;

    log_msg("js message: %s", text);
    handle_choice(text);

    if (real_free)
        real_free(text);
}

#ifdef PEN_DEBUG_PROBE
static gboolean debug_probe_timeout(void *data)
{
    WebKitWebView *view = (WebKitWebView *)data;
    static const char probe_js[] =
        "(function(){"
        "var out={w:innerWidth,h:innerHeight,dpr:devicePixelRatio,title:document.title,"
        "inputs:[],cands:[]};"
        "function R(e){var r=e.getBoundingClientRect();"
        "return [Math.round(r.left),Math.round(r.top),Math.round(r.width),Math.round(r.height)];}"
        "var ins=document.querySelectorAll('input[type=file]');"
        "for(var i=0;i<ins.length;i++){var e=ins[i];"
        "out.inputs.push({accept:e.accept||'',multiple:!!e.multiple,"
        "disp:getComputedStyle(e).display,rect:R(e)});}"
        "var all=document.querySelectorAll('button,[role=button],a,label,div,span');"
        "for(var i=0;i<all.length&&out.cands.length<30;i++){var e=all[i];"
        "var t=(e.innerText||'').trim();var a=e.getAttribute('aria-label')||'';"
        "var ti=e.getAttribute('title')||'';if(t.length>24)t=t.slice(0,24);"
        "if(/濠电偞鍨堕幐鎼佹晝閿濆洦顫曠紒澶堝劦閺屾盯濡烽妷銉㈡寖婵犫拃鍕窡闂備胶绮幐鍡涘川椤撗勬瘓|闂備礁鎼崐绋棵洪敐鍛瀻妞わ絻鍨藉濠氬礋椤愩埄浠瑰┑鐐叉－閺嗗秹姊洪悜鈺傛珖妞ゎ厼鐗撳畷顒傚緤閹绢喗鐓欑€瑰嫭澹嗚倴闂佸憡鐟ラ挊锕梡load|attach|photo|image|file/i.test(t+' '+a+' '+ti))"
        "out.cands.push({tag:e.tagName,txt:t,aria:a,title:ti,rect:R(e)});}"
        "try{window.webkit.messageHandlers.penchooser.postMessage('probe:'+JSON.stringify(out));}catch(e){}"
        "document.addEventListener('touchstart',function(ev){var t=ev.touches[0];if(t){"
        "try{window.webkit.messageHandlers.penchooser.postMessage('touch:'+"
        "Math.round(t.clientX)+','+Math.round(t.clientY));}catch(err){}}},true);"
        "var f=ins[0];if(f){try{f.click();"
        "window.webkit.messageHandlers.penchooser.postMessage('clicked-input');}"
        "catch(e){window.webkit.messageHandlers.penchooser.postMessage('click-error:'+e);}}"
        "else{try{window.webkit.messageHandlers.penchooser.postMessage('no-file-input');}catch(e){}}"
        "})();";

    log_msg("debug probe firing");
    if (real_eval_js && view)
        real_eval_js(view, probe_js, -1, 0, 0, 0, 0, 0);
    if (real_object_unref)
        real_object_unref(view);
    return 0;
}

static void maybe_debug_probe(WebKitWebView *view, const char *title)
{
    static int done = 0;

    if (done || !view || !title)
        return;
    if (!strstr(title, "DeepSeek"))
        return;

    done = 1;
    log_msg("debug probe scheduled");
    if (real_timeout_add && real_object_ref)
        real_timeout_add(2500, debug_probe_timeout, real_object_ref(view));
}
#endif

static void on_title_changed(void *object, void *pspec, void *data)
{
    WebKitWebView *view = (WebKitWebView *)object;
    const char *title;

    (void)pspec;
    (void)data;

    if (!real_get_title || !view)
        return;

    title = real_get_title(view);
    if (!title)
        return;

    if (debug_enabled())
        log_msg("title: %.200s", title);

#ifdef PEN_DEBUG_PROBE
    maybe_debug_probe(view, title);
#endif

    if (strncmp(title, CHOICE_PREFIX, CHOICE_PREFIX_LEN) != 0)
        return;

    log_msg("title choice: %s", title + CHOICE_PREFIX_LEN);
    eval_js(view, "try{document.title=window.__penOrigTitle||'';}catch(e){}");
    handle_choice(title + CHOICE_PREFIX_LEN);
}

/* ------------------------------------------------------------------ */
/* Hook installation                                                  */
/* ------------------------------------------------------------------ */

static void ensure_message_handler(WebKitWebView *view)
{
    WebKitUserContentManager *ucm;
    int i;

    if (!real_get_ucm)
        return;

    ucm = real_get_ucm(view);
    if (!ucm) {
        log_msg("no user content manager");
        return;
    }

    for (i = 0; i < hooked_ucm_count; i++) {
        if (hooked_ucms[i] == ucm)
            return;
    }
    if (hooked_ucm_count >= MAX_HOOKED_UCM)
        return;

    hooked_ucms[hooked_ucm_count++] = ucm;

    if (real_register_handler) {
        gboolean ok = real_register_handler(ucm, MSG_HANDLER_NAME, 0);
        log_msg("message handler registered=%d", ok ? 1 : 0);
    }
    if (real_signal_connect_data)
        real_signal_connect_data(ucm,
                                 "script-message-received::" MSG_HANDLER_NAME,
                                 (void *)on_script_message, 0, 0, 0);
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

    resolve_symbols();

    hooked_views[hooked_count++] = view;

    if (!real_signal_connect_data) {
        log_msg("g_signal_connect_data missing");
        return;
    }

    real_signal_connect_data(view, "run-file-chooser",
                             (void *)on_run_file_chooser, 0, 0, 0);
    real_signal_connect_data(view, "notify::title",
                             (void *)on_title_changed, 0, 0, 0);
    real_signal_connect_data(view, "load-failed",
                             (void *)on_load_failed, 0, 0, 0);
    real_signal_connect_data(view, "load-changed",
                             (void *)on_load_changed, 0, 0, 0);
    ensure_message_handler(view);
    start_http_server();

    {
        static int swept = 0;
        if (!swept) {
            swept = 1;
            sweep_stale_captures();
            sweep_old_thumbs();
        }
    }

    {
        static int tick_scheduled = 0;
        if (!tick_scheduled && real_object_ref && real_timeout_add) {
            const char *tick = getenv("PEN_REPAINT_TICK");
            tick_scheduled = 1;
            if (tick && !strcmp(tick, "1"))
                real_timeout_add(4000, repaint_tick, real_object_ref(view));
            real_timeout_add(5000, chooser_probe_timeout,
                             real_object_ref(view));
        }
    }

    log_msg("hooked view %p", (void *)view);
}

static int auto_select_old(WebKitFileChooserRequest *request)
{
    char path[1024];
    const char *files[2];
    int used;

    used = pick_photo(next_index, path, sizeof(path));
    if (used < 0) {
        log_msg("no photo found, leaving chooser untouched");
        return 0;
    }

    files[0] = path;
    files[1] = 0;
    real_select_files(request, files);
    next_index = used + 1;

    log_msg("auto-selected #%d/%d: %s", used + 1, photo_count, path);
    return 1;
}

static int on_run_file_chooser(WebKitWebView *view,
                               WebKitFileChooserRequest *request,
                               void *user_data)
{
    (void)user_data;

    resolve_symbols();

    if (!real_select_files) {
        log_msg("select_files symbol missing");
        return 0;
    }

    if (!choice_ui_enabled() || !real_eval_js || !real_object_ref) {
        log_msg("choice ui disabled/unavailable, using v1 auto-select");
        return auto_select_old(request);
    }

    if (chooser.req)
        abort_pending("new request", 1);

    chooser.view = (WebKitWebView *)real_object_ref(view);
    chooser.req = (WebKitFileChooserRequest *)real_object_ref(request);
    chooser.active = 1;
    chooser.busy = 0;
    chooser.pid = 0;
    chooser.preview_pid = 0;
    chooser.timeout_id = 0;
    chooser.multiple = real_get_select_multiple
                           ? (real_get_select_multiple(request) ? 1 : 0)
                           : 0;

    build_gallery_snapshot();
    log_msg("chooser multiple=%d", chooser.multiple);
    {
        char *script = build_chooser_js();
        if (script) {
            log_msg("chooser js len=%d", (int)strlen(script));
            eval_js(view, script);
            free(script);
        } else {
            log_msg("chooser js build failed");
        }
    }
    log_msg("chooser shown");
    return 1;
}

/* ------------------------------------------------------------------ */
/* Interposed WebKit entry points (used only to learn the view)       */
/* ------------------------------------------------------------------ */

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

#ifdef PEN_TEST_URL_HOOK
    {
        static int test_url_done = 0;
        if (!test_url_done) {
            int fd = open("/userdisk/pen_test.html", O_RDONLY);
            if (fd >= 0) {
                static char html[65536];
                ssize_t n = read(fd, html, sizeof(html) - 1);
                close(fd);
                if (n > 0) {
                    html[n] = '\0';
                    test_url_done = 1;
                    log_msg("test html override: %ld bytes", (long)n);
                    {
                        void (*load_html_fn)(WebKitWebView *, const char *,
                                             const char *) =
                            (void (*)(WebKitWebView *, const char *,
                                      const char *))
                                dlsym(RTLD_NEXT,
                                      "webkit_web_view_load_html");
                        if (load_html_fn)
                            load_html_fn(view, html, "file:///userdisk/");
                        else if (real_load_uri)
                            real_load_uri(view,
                                          "file:///userdisk/pen_test.html");
                    }
                    schedule_probe(view, 3000);
                    schedule_probe(view, 8000);
                    return;
                }
            }
        }
    }
#endif

    if (chooser.view == view)
        abort_pending("load_uri", 1);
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
    if (chooser.view == view)
        abort_pending("load_html", 1);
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
    if (chooser.view == view)
        abort_pending("reload", 1);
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
    if (chooser.view == view)
        abort_pending("reload_bypass_cache", 1);
    reset_selection("reload_bypass_cache");
    if (real_reload_bypass_cache)
        real_reload_bypass_cache(view);
}

/* ------------------------------------------------------------------ */
/* Touch interception while the native keyboard is active             */
/* ------------------------------------------------------------------ */

ssize_t read(int fd, void *buf, size_t count)
{
    static ssize_t (*real_read_fn)(int, void *, size_t);
    static int swallow_logged = 0;
    char scratch[64];

    if (!real_read_fn)
        real_read_fn =
            (ssize_t (*)(int, void *, size_t))dlsym(RTLD_NEXT, "read");

    if (keyboard_active() && fd_is_input_device(fd)) {
        ssize_t got = real_read_fn(fd, scratch, sizeof(scratch));
        size_t n = count < sizeof(scratch) ? count : sizeof(scratch);
        if (!swallow_logged) {
            swallow_logged = 1;
            log_msg("keyboard active: swallowing touch fd=%d", fd);
        }
        if (got <= 0)
            return got;
        /* Feed WPE a harmless SYN event instead of the real touch. */
        memset(buf, 0, n);
        return (ssize_t)n;
    }
    swallow_logged = 0;
    return real_read_fn(fd, buf, count);
}

/* ------------------------------------------------------------------ */
/* Self test (photo picking only; run outside the browser)            */
/* ------------------------------------------------------------------ */

static void run_selftest(void)
{
    char path[1024];
    int i, used;

    for (i = 0; i < 3; i++) {
        used = pick_photo(next_index, path, sizeof(path));
        log_msg("[selftest] pick %d -> index %d: %s", i + 1, used,
                used < 0 ? "(none)" : path);
        if (used < 0)
            return;
        next_index = used + 1;
    }

    reset_selection("selftest");
    used = pick_photo(next_index, path, sizeof(path));
    log_msg("[selftest] after reset -> index %d: %s", used,
            used < 0 ? "(none)" : path);
}

__attribute__((constructor))
static void pen_file_chooser_init(void)
{
    log_msg("shim loaded (choice ui)");
    kill_stale_previews();
    if (getenv("PEN_UPLOAD_SELFTEST"))
        run_selftest();
}
