#include "logger.h"
#include <stdarg.h>

static pthread_mutex_t g_time_lock = PTHREAD_MUTEX_INITIALIZER;

int logger_init(Logger *log, const char *path)
{
    if (!log) return -1;
    log->fp = NULL;
    pthread_mutex_init(&log->lock, NULL);

    if (path && *path) {
        log->fp = fopen(path, "a");
        if (!log->fp) {
            fprintf(stderr, "logger: cannot open %s: %s (stdout only)\n",
                    path, strerror(errno));
        } else {
            setvbuf(log->fp, NULL, _IOLBF, 0);
        }
    }
    return 0;
}

void logger_close(Logger *log)
{
    if (!log) return;
    pthread_mutex_lock(&log->lock);
    if (log->fp) {
        fclose(log->fp);
        log->fp = NULL;
    }
    pthread_mutex_unlock(&log->lock);
}

/* localtime() returns a pointer to static storage, so guard it ourselves.
 * This avoids depending on localtime_r / localtime_s across platforms. */
static void timestamp(char *buf, size_t bufsz)
{
    time_t now = time(NULL);
    struct tm tm_buf;
    struct tm *tm;

    pthread_mutex_lock(&g_time_lock);
    tm = localtime(&now);
    if (tm) memcpy(&tm_buf, tm, sizeof(tm_buf));
    pthread_mutex_unlock(&g_time_lock);

    if (!tm) {
        snprintf(buf, bufsz, "---------- --:--:--");
        return;
    }
    strftime(buf, bufsz, "%Y-%m-%d %H:%M:%S", &tm_buf);
}

void logger_message(Logger *log, const char *fmt, ...)
{
    char msg[1024];
    char ts[32];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    timestamp(ts, sizeof(ts));
    pthread_mutex_lock(&log->lock);
    printf("[%s] %s\n", ts, msg);
    fflush(stdout);
    if (log->fp) {
        fprintf(log->fp, "[%s] %s\n", ts, msg);
        fflush(log->fp);
    }
    pthread_mutex_unlock(&log->lock);
}

void logger_access(Logger *log, const char *ip, const char *request_line,
                   int status, long bytes, long elapsed_ms)
{
    char ts[32];
    timestamp(ts, sizeof(ts));

    /* Escape quotes/backslashes in the request line so each log record stays
     * on one line and keeps the conventional quoted format. */
    char safe[3072];
    size_t j = 0;
    for (const char *p = request_line; *p && j + 2 < sizeof(safe); ++p) {
        if (*p == '"' || *p == '\\' || *p == '\n' || *p == '\r') {
            safe[j++] = '\\';
            if (*p == '\n') safe[j++] = 'n';
            else if (*p == '\r') safe[j++] = 'r';
            else safe[j++] = *p;
        } else {
            safe[j++] = *p;
        }
    }
    safe[j] = '\0';

    pthread_mutex_lock(&log->lock);
    printf("[%s] %s \"%s\" %d %ld %ldms\n", ts, ip, safe, status, bytes, elapsed_ms);
    fflush(stdout);
    if (log->fp) {
        fprintf(log->fp, "[%s] %s \"%s\" %d %ld %ldms\n",
                ts, ip, safe, status, bytes, elapsed_ms);
        fflush(log->fp);
    }
    pthread_mutex_unlock(&log->lock);
}
