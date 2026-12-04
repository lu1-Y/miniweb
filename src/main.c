#include "server.h"

#define MINIWEB_VERSION "1.0.0"

static void usage(const char *prog)
{
    printf("miniweb %s - a small concurrent static web server in C\n\n", MINIWEB_VERSION);
    printf("Usage: %s [options]\n\n", prog);
    printf("  -c <file>      config file (default: ./miniweb.conf)\n");
    printf("  -p <port>      override listening port\n");
    printf("  -t <threads>   override worker thread count\n");
    printf("  -h             show this help\n");
    printf("  -v             show version\n\n");
    printf("Example: %s -c ./miniweb.conf -p 8080\n", prog);
}

int main(int argc, char **argv)
{
    Config cfg;
    const char *config_path = DEFAULT_CONFIG_PATH;
    int port_override = 0;
    int thread_override = 0;
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("miniweb %s\n", MINIWEB_VERSION);
            return 0;
        }
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            config_path = argv[++i];
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port_override = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            thread_override = atoi(argv[++i]);
        } else {
            fprintf(stderr, "unknown or incomplete argument: %s\n", argv[i]);
            usage(argv[0]);
            return 1;
        }
    }

    if (config_load(&cfg, config_path) != 0) return 1;
    if (port_override > 0 && port_override <= 65535) cfg.port = port_override;
    if (thread_override > 0 && thread_override <= 256) cfg.threads = thread_override;
    config_print(&cfg);

    return server_run(&cfg) == 0 ? 0 : 1;
}
