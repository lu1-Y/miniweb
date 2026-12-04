#include "handler.h"
#include "http.h"
#include "mime.h"
#include <dirent.h>
#include <stdarg.h>

#define IO_BUFFER_SIZE 16384

/* ------------------------------------------------------------------ */
/* dynamic string buffer (used to build the directory listing)         */
/* ------------------------------------------------------------------ */

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} Buf;

static int buf_appendf(Buf *b, const char *fmt, ...)
{
    va_list ap, ap2;
    int n;

    va_start(ap, fmt);
    va_copy(ap2, ap);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) { va_end(ap2); return -1; }

    if (b->len + (size_t)n + 1 > b->cap) {
        size_t need = b->len + (size_t)n + 1;
        size_t cap = b->cap ? b->cap : 4096;
        char *p;
        while (cap < need) cap *= 2;
        p = (char *)realloc(b->data, cap);
        if (!p) { va_end(ap2); return -1; }
        b->data = p;
        b->cap = cap;
    }
    vsnprintf(b->data + b->len, b->cap - b->len, fmt, ap2);
    va_end(ap2);
    b->len += (size_t)n;
    return 0;
}

static void buf_free(Buf *b) { free(b->data); b->data = NULL; b->len = b->cap = 0; }

/* ------------------------------------------------------------------ */
/* socket / HTTP output helpers                                        */
/* ------------------------------------------------------------------ */

static int send_all(int fd, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = send(fd, buf + off, len - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        off += (size_t)n;
    }
    return 0;
}

static pthread_mutex_t g_gmtime_lock = PTHREAD_MUTEX_INITIALIZER;

static void http_date(char *buf, size_t bufsz)
{
    time_t now = time(NULL);
    struct tm tm_buf;
    struct tm *tm;

    pthread_mutex_lock(&g_gmtime_lock);
    tm = gmtime(&now);
    if (tm) memcpy(&tm_buf, tm, sizeof(tm_buf));
    pthread_mutex_unlock(&g_gmtime_lock);

    if (!tm) { buf[0] = '\0'; return; }
    strftime(buf, bufsz, "%a, %d %b %Y %H:%M:%S GMT", &tm_buf);
}

static int send_headers(int fd, int status, const char *ctype,
                        long body_len, const char *extra)
{
    char date[64];
    char head[1024];
    int n;

    http_date(date, sizeof(date));
    n = snprintf(head, sizeof(head),
                 "HTTP/1.1 %d %s\r\n"
                 "Server: miniweb/1.0\r\n"
                 "Date: %s\r\n"
                 "Content-Type: %s\r\n"
                 "Content-Length: %ld\r\n"
                 "Connection: close\r\n"
                 "%s"
                 "\r\n",
                 status, http_status_text(status), date, ctype,
                 body_len, extra ? extra : "");
    if (n < 0 || (size_t)n >= sizeof(head)) return -1;
    return send_all(fd, head, (size_t)n);
}

/* ------------------------------------------------------------------ */
/* error pages                                                         */
/* ------------------------------------------------------------------ */

static int send_error(int fd, int status, const char *detail, long *bytes)
{
    Buf body = {0};
    const char *text = http_status_text(status);
    const char *extra = (status == 405) ? "Allow: GET\r\n" : NULL;

    buf_appendf(&body,
                "<!DOCTYPE html>\n"
                "<html lang=\"en\"><head><meta charset=\"utf-8\">\n"
                "<title>%d %s</title>\n"
                "<style>body{font-family:system-ui,sans-serif;background:#f7f8fa;"
                "color:#222;margin:0;display:flex;min-height:100vh;align-items:center;"
                "justify-content:center}.box{background:#fff;padding:40px 48px;"
                "border-radius:12px;box-shadow:0 4px 20px #0001;max-width:560px}"
                "h1{font-size:28px;margin:0 0 8px}h1 span{color:#666;font-size:20px}"
                "p{color:#555;line-height:1.6}a{color:#0969da}</style></head><body>\n"
                "<div class=\"box\"><h1>%d <span>%s</span></h1><p>%s</p>"
                "<p><a href=\"/\">Back to home</a></p></div></body></html>\n",
                status, text, status, text, detail ? detail : "");

    if (send_headers(fd, status, "text/html; charset=utf-8",
                     (long)body.len, extra) != 0) {
        buf_free(&body);
        *bytes = 0;
        return -1;
    }
    if (send_all(fd, body.data ? body.data : "", body.len) != 0) {
        buf_free(&body);
        *bytes = 0;
        return -1;
    }
    *bytes = (long)body.len;
    buf_free(&body);
    return 0;
}

/* ------------------------------------------------------------------ */
/* security: confine every resolved path to webroot                    */
/* ------------------------------------------------------------------ */

static int is_separator(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

static int has_dotdot_segment(const char *path)
{
    const char *p = path;
    while (*p) {
        if (p[0] == '.' && p[1] == '.') {
            char next = p[2];
            if (next == '\0' || next == '/') return 1;
        }
        p = strchr(p, '/');
        if (!p) break;
        ++p;
    }
    return 0;
}

#ifdef _WIN32
static char *mw_realpath(const char *path, char *out)
{
    char *r = _fullpath(out, path, PATH_MAX);
    if (r) {
        /* _fullpath() preserves a trailing '\' (e.g. for "C:\dir\" or a
         * path ending in '/'), which would make the prefix check below
         * fail. POSIX realpath() never returns one, so normalise here. */
        size_t n = strlen(r);
        while (n > 3 && (r[n - 1] == '\\' || r[n - 1] == '/')) r[--n] = '\0';
    }
    return r;
}
#else
static char *mw_realpath(const char *path, char *out)
{
    return realpath(path, out);
}
#endif

/* Returns 200 when `uri` maps to a safe existing path, otherwise the HTTP
 * status that the caller should send. */
static int resolve_safe_path(const char *webroot, const char *uri,
                             char *out, size_t outsz)
{
    char root[PATH_MAX];
    char candidate[PATH_MAX];
    char resolved[PATH_MAX];
    size_t root_len;

    /* Reject traversal syntactically first (fast, and easy to explain). */
    if (has_dotdot_segment(uri)) return 403;

    if (!mw_realpath(webroot, root)) return 500;
    root_len = strlen(root);

    if (snprintf(candidate, sizeof(candidate), "%s%s", root, uri) >=
        (int)sizeof(candidate)) {
        return 404;
    }
#ifdef DEBUG_PATH
    fprintf(stderr, "DBG webroot=[%s] root=[%s] uri=[%s] candidate=[%s]\n",
            webroot, root, uri, candidate);
#endif

    /* realpath() resolves symlinks too, so a link inside webroot that points
     * outside is rejected by the prefix check below. */
    if (!mw_realpath(candidate, resolved)) {
#ifdef DEBUG_PATH
        fprintf(stderr, "DBG realpath FAILED errno=%d (%s)\n", errno, strerror(errno));
#endif
        if (errno == EACCES) return 403;
        return 404;
    }
#ifdef DEBUG_PATH
    fprintf(stderr, "DBG resolved=[%s]\n", resolved);
#endif

    /* A webroot of "/" legitimately contains everything. */
    if (!(root_len == 1 && root[0] == '/') &&
        (strncmp(resolved, root, root_len) != 0 ||
         (resolved[root_len] != '\0' && !is_separator(resolved[root_len])))) {
        return 403;
    }
    if (strlen(resolved) >= outsz) return 404;
    snprintf(out, outsz, "%s", resolved);
    return 200;
}

/* ------------------------------------------------------------------ */
/* directory listing                                                   */
/* ------------------------------------------------------------------ */

typedef struct {
    char name[512];
    int  is_dir;
} Entry;

static int cmp_entry(const void *a, const void *b)
{
    const Entry *ea = (const Entry *)a;
    const Entry *eb = (const Entry *)b;
    if (ea->is_dir != eb->is_dir) return ea->is_dir ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

static void html_escape(Buf *b, const char *s)
{
    for (; *s; ++s) {
        switch (*s) {
            case '&':  buf_appendf(b, "&amp;");  break;
            case '<':  buf_appendf(b, "&lt;");   break;
            case '>':  buf_appendf(b, "&gt;");   break;
            case '"':  buf_appendf(b, "&quot;"); break;
            case '\'': buf_appendf(b, "&#39;");  break;
            default:   buf_appendf(b, "%c", *s); break;
        }
    }
}

static void url_encode(Buf *b, const char *s)
{
    const unsigned char *p = (const unsigned char *)s;

    for (; *p; ++p) {
        if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            buf_appendf(b, "%c", *p);
        } else {
            buf_appendf(b, "%%%02X", *p);
        }
    }
}

static int serve_directory(int fd, const char *path, const char *uri, long *bytes)
{
    DIR *dir;
    struct dirent *de;
    Entry *entries = NULL;
    int count = 0, cap = 0, i;
    char full[PATH_MAX];
    Buf body = {0};
    char prefix[HTTP_MAX_URI];

    dir = opendir(path);
    if (!dir) return (errno == EACCES) ? 403 : 500;

    while ((de = readdir(dir)) != NULL) {
        struct stat st;
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (snprintf(full, sizeof(full), "%s/%s", path, de->d_name) >=
            (int)sizeof(full)) continue;
        if (stat(full, &st) != 0) continue;
        if (count == cap) {
            int newcap = cap ? cap * 2 : 32;
            Entry *p = (Entry *)realloc(entries, (size_t)newcap * sizeof(Entry));
            if (!p) break;
            entries = p;
            cap = newcap;
        }
        snprintf(entries[count].name, sizeof(entries[count].name), "%s", de->d_name);
        entries[count].is_dir = S_ISDIR(st.st_mode);
        ++count;
    }
    closedir(dir);

    if (count > 1) qsort(entries, (size_t)count, sizeof(Entry), cmp_entry);

    snprintf(prefix, sizeof(prefix), "%s", uri);
    if (prefix[0] == '\0' || prefix[strlen(prefix) - 1] != '/') {
        size_t n = strlen(prefix);
        if (n + 1 < sizeof(prefix)) { prefix[n] = '/'; prefix[n + 1] = '\0'; }
    }

    buf_appendf(&body,
                "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n"
                "<title>Index of %s</title>\n"
                "<style>body{font-family:system-ui,sans-serif;background:#f7f8fa;"
                "color:#222;margin:0;padding:40px}h1{font-size:22px}ul{list-style:none;"
                "padding:0;background:#fff;border-radius:8px;max-width:720px}"
                "li{padding:8px 16px;border-bottom:1px solid #eee}li:last-child{border:0}"
                "a{color:#0969da;text-decoration:none}a:hover{text-decoration:underline}"
                ".dir:before{content:\"\\1F4C1 \"}.file:before{content:\"\\1F4C4 \"}"
                "</style></head><body><h1>Index of ", uri);
    html_escape(&body, uri);
    buf_appendf(&body, "</h1><ul>\n");

    for (i = 0; i < count; ++i) {
        buf_appendf(&body, "<li class=\"%s\"><a href=\"",
                    entries[i].is_dir ? "dir" : "file");
        html_escape(&body, prefix);
        url_encode(&body, entries[i].name);
        if (entries[i].is_dir) buf_appendf(&body, "/");
        buf_appendf(&body, "\">");
        html_escape(&body, entries[i].name);
        if (entries[i].is_dir) buf_appendf(&body, "/");
        buf_appendf(&body, "</a></li>\n");
    }
    buf_appendf(&body, "</ul></body></html>\n");
    free(entries);

    if (send_headers(fd, 200, "text/html; charset=utf-8",
                     (long)body.len, NULL) != 0 ||
        send_all(fd, body.data ? body.data : "", body.len) != 0) {
        buf_free(&body);
        *bytes = 0;
        return -1;
    }
    *bytes = (long)body.len;
    buf_free(&body);
    return 200;
}

/* ------------------------------------------------------------------ */
/* regular file                                                        */
/* ------------------------------------------------------------------ */

static int serve_file(int fd, const char *path, const struct stat *st, long *bytes)
{
    FILE *fp;
    char buf[IO_BUFFER_SIZE];
    size_t n;
    long total = 0;

    fp = fopen(path, "rb");
    if (!fp) return (errno == EACCES) ? 403 : 500;

    if (send_headers(fd, 200, mime_from_path(path),
                     (long)st->st_size, NULL) != 0) {
        fclose(fp);
        *bytes = 0;
        return -1;
    }
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        if (send_all(fd, buf, n) != 0) break;
        total += (long)n;
    }
    fclose(fp);
    *bytes = total;
    return 200;
}

/* ------------------------------------------------------------------ */
/* per-connection entry point                                          */
/* ------------------------------------------------------------------ */

static int read_request(int fd, char *buf, size_t bufsz, size_t *outlen)
{
    size_t total = 0;

    while (total + 1 < bufsz) {
        ssize_t n = recv(fd, buf + total, bufsz - 1 - total, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -2;                      /* network error / timeout */
        }
        if (n == 0) return -1;              /* peer closed */
        total += (size_t)n;
        buf[total] = '\0';
        if (strstr(buf, "\r\n\r\n") || strstr(buf, "\n\n")) {
            *outlen = total;
            return 0;
        }
    }
    return -3;                              /* headers too large */
}

void handler_handle_client(ClientTask *task, HandlerContext *ctx)
{
    char buf[HTTP_MAX_REQUEST + 1];
    size_t len = 0;
    HttpRequest req;
    HttpParseResult pr;

    memset(&req, 0, sizeof(req));
    char resolved[PATH_MAX];
    char index_path[PATH_MAX];
    struct stat st;
    int status = 500, read_rc;
    long bytes = 0, elapsed;
    long start = mw_now_ms();

    read_rc = read_request(task->fd, buf, sizeof(buf), &len);
    if (read_rc == -1) {                    /* client hung up quietly */
        mw_close(task->fd);
        return;
    }
    if (read_rc == -2 || read_rc == -3) {
        status = (read_rc == -3) ? 400 : 400;
        bytes = 0;
        send_error(task->fd, status,
                   read_rc == -3 ? "Request headers are too large." :
                                   "Failed to read the request.", &bytes);
        goto done;
    }

    pr = http_parse(buf, len, &req);
    if (pr == HTTP_PARSE_INCOMPLETE) {
        status = 400;
        send_error(task->fd, 400, "Incomplete request headers.", &bytes);
        goto done;
    }
    if (pr != HTTP_PARSE_OK) {
        status = (pr == HTTP_PARSE_TOO_LARGE) ? 400 : 400;
        send_error(task->fd, status, "Malformed HTTP request.", &bytes);
        goto done;
    }

    if (strcasecmp(req.method, "GET") != 0) {
        status = 405;
        send_error(task->fd, 405, "Only GET requests are supported.", &bytes);
        goto done;
    }

    status = resolve_safe_path(ctx->config->webroot, req.uri,
                               resolved, sizeof(resolved));
    if (status != 200) {
        const char *msg =
            (status == 403) ? "Access denied: path is outside the web root." :
            (status == 500) ? "Web root is missing or not accessible." :
                              "The requested resource does not exist.";
        send_error(task->fd, status, msg, &bytes);
        goto done;
    }

    if (stat(resolved, &st) != 0) {
        status = (errno == EACCES) ? 403 :
                 (errno == ENOENT) ? 404 : 500;
        send_error(task->fd, status, "The requested resource is unavailable.", &bytes);
        goto done;
    }

    if (S_ISDIR(st.st_mode)) {
        if (snprintf(index_path, sizeof(index_path), "%s/index.html", resolved) <
            (int)sizeof(index_path)) {
            struct stat ist;
            if (stat(index_path, &ist) == 0 && S_ISREG(ist.st_mode)) {
                status = serve_file(task->fd, index_path, &ist, &bytes);
                goto done;
            }
        }
        status = serve_directory(task->fd, resolved, req.uri, &bytes);
    } else if (S_ISREG(st.st_mode)) {
        status = serve_file(task->fd, resolved, &st, &bytes);
    } else {
        status = 404;
        send_error(task->fd, 404, "The requested resource is not a file.", &bytes);
    }

done:
    elapsed = mw_now_ms() - start;
    logger_access(ctx->logger, task->ip, req.request_line[0] ? req.request_line : "-",
                  status, bytes, elapsed);
    mw_close(task->fd);
}
