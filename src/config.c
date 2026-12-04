#include "config.h"

static void trim(char *s)
{
    char *start = s;
    char *end;

    while (*start && isspace((unsigned char)*start)) ++start;
    if (start != s) memmove(s, start, strlen(start) + 1);
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) --end;
    *end = '\0';
}

static int is_absolute_path(const char *p)
{
    return p[0] == '/' || p[0] == '\\' ||
           (isalpha((unsigned char)p[0]) && p[1] == ':');
}

/* Directory part of a config path, used as the base for relative paths. */
static void config_dir(const char *path, char *dir, size_t dirsz)
{
    const char *slash = NULL;
    const char *p;

    for (p = path; *p; ++p) {
        if (*p == '/' || *p == '\\') slash = p;
    }
    if (!slash) {
        snprintf(dir, dirsz, ".");
        return;
    }
    size_t n = (size_t)(slash - path);
    if (n == 0) n = 1;                 /* "/x.conf" -> "/" */
    if (n >= dirsz) n = dirsz - 1;
    memcpy(dir, path, n);
    dir[n] = '\0';
}

static void resolve_path(const char *base, const char *value,
                         char *out, size_t outsz)
{
    if (is_absolute_path(value)) {
        snprintf(out, outsz, "%s", value);
    } else {
        snprintf(out, outsz, "%s/%s", base, value);
    }
}

void config_print(const Config *cfg)
{
    printf("config: port=%d threads=%d queue_size=%d\n",
           cfg->port, cfg->threads, cfg->queue_size);
    printf("config: webroot=%s\n", cfg->webroot);
    printf("config: log_path=%s\n", cfg->log_path);
}

int config_load(Config *cfg, const char *path)
{
    FILE *fp;
    char line[1024];
    char base[PATH_MAX];
    int lineno = 0;

    if (!cfg) return -1;

    cfg->port       = DEFAULT_PORT;
    cfg->threads    = DEFAULT_THREADS;
    cfg->queue_size = DEFAULT_QUEUE_SIZE;
    snprintf(cfg->webroot, sizeof(cfg->webroot), "%s", DEFAULT_WEBROOT);
    snprintf(cfg->log_path, sizeof(cfg->log_path), "%s", DEFAULT_LOG_PATH);

    if (!path || !*path) path = DEFAULT_CONFIG_PATH;
    config_dir(path, base, sizeof(base));

    fp = fopen(path, "r");
    if (!fp) {
        if (errno == ENOENT) {
            printf("config: %s not found, using defaults\n", path);
            return 0;
        }
        fprintf(stderr, "config: cannot open %s: %s\n", path, strerror(errno));
        return -1;
    }

    while (fgets(line, sizeof(line), fp)) {
        char *key, *value, *eq, *comment;
        long n;

        ++lineno;
        /* Strip line ending, then trim. */
        line[strcspn(line, "\r\n")] = '\0';
        trim(line);
        if (!*line || *line == '#') continue;

        eq = strchr(line, '=');
        if (!eq) {
            fprintf(stderr, "config: %s:%d: missing '=', ignored\n", path, lineno);
            continue;
        }
        *eq = '\0';
        key = line;
        value = eq + 1;
        trim(key);
        trim(value);

        /* Strip inline comment and optional quotes. */
        comment = strchr(value, '#');
        if (comment) { *comment = '\0'; trim(value); }
        if (strlen(value) >= 2 &&
            ((value[0] == '"' && value[strlen(value) - 1] == '"') ||
             (value[0] == '\'' && value[strlen(value) - 1] == '\''))) {
            value[strlen(value) - 1] = '\0';
            ++value;
        }
        if (!*value) continue;

        if (strcasecmp(key, "port") == 0 ||
            strcasecmp(key, "listen_port") == 0) {
            n = strtol(value, NULL, 10);
            if (n < 1 || n > 65535) {
                fprintf(stderr, "config: %s:%d: invalid port %s\n", path, lineno, value);
                continue;
            }
            cfg->port = (int)n;
        } else if (strcasecmp(key, "threads") == 0 ||
                   strcasecmp(key, "thread_count") == 0 ||
                   strcasecmp(key, "worker_threads") == 0) {
            n = strtol(value, NULL, 10);
            if (n < 1 || n > 256) {
                fprintf(stderr, "config: %s:%d: invalid thread count %s\n", path, lineno, value);
                continue;
            }
            cfg->threads = (int)n;
        } else if (strcasecmp(key, "queue_size") == 0 ||
                   strcasecmp(key, "backlog") == 0) {
            n = strtol(value, NULL, 10);
            if (n < 1 || n > 65536) {
                fprintf(stderr, "config: %s:%d: invalid queue size %s\n", path, lineno, value);
                continue;
            }
            cfg->queue_size = (int)n;
        } else if (strcasecmp(key, "webroot") == 0 ||
                   strcasecmp(key, "root") == 0) {
            resolve_path(base, value, cfg->webroot, sizeof(cfg->webroot));
        } else if (strcasecmp(key, "log") == 0 ||
                   strcasecmp(key, "log_path") == 0 ||
                   strcasecmp(key, "access_log") == 0) {
            resolve_path(base, value, cfg->log_path, sizeof(cfg->log_path));
        } else {
            fprintf(stderr, "config: %s:%d: unknown key '%s', ignored\n", path, lineno, key);
        }
    }

    fclose(fp);
    return 0;
}
