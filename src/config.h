#ifndef MINIWEB_CONFIG_H
#define MINIWEB_CONFIG_H

#include "portable.h"

#define DEFAULT_PORT        8080
#define DEFAULT_THREADS     4
#define DEFAULT_QUEUE_SIZE  64
#define DEFAULT_WEBROOT     "./webroot"
#define DEFAULT_LOG_PATH    "./miniweb.log"
#define DEFAULT_CONFIG_PATH "./miniweb.conf"

typedef struct {
    int  port;
    int  threads;
    int  queue_size;
    char webroot[PATH_MAX];
    char log_path[PATH_MAX];
} Config;

/*
 * Load key = value pairs from `path`.
 * Missing file is NOT an error: all defaults are applied and 0 is returned.
 * Relative webroot/log paths are resolved against the directory holding the
 * config file, so `./miniweb -c /etc/miniweb.conf` works from any cwd.
 */
int  config_load(Config *cfg, const char *path);
void config_print(const Config *cfg);

#endif /* MINIWEB_CONFIG_H */
