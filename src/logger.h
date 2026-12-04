#ifndef MINIWEB_LOGGER_H
#define MINIWEB_LOGGER_H

#include "portable.h"

typedef struct {
    FILE *fp;
    pthread_mutex_t lock;   /* several workers append concurrently */
} Logger;

int  logger_init(Logger *log, const char *path);
void logger_close(Logger *log);

void logger_message(Logger *log, const char *fmt, ...);

/* [2026-12-04 13:20:01] 127.0.0.1 "GET / HTTP/1.1" 200 1234 3ms */
void logger_access(Logger *log, const char *ip, const char *request_line,
                   int status, long bytes, long elapsed_ms);

#endif /* MINIWEB_LOGGER_H */
