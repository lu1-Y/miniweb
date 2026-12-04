#include "server.h"
#include "logger.h"
#include "threadpool.h"

#include <signal.h>
#ifndef _WIN32
#include <sys/select.h>     /* on Windows select() comes from winsock2.h */
#endif

volatile sig_atomic_t g_server_stop = 0;

static void on_stop_signal(int sig)
{
    (void)sig;              /* async-signal-safe: just flip a flag */
    g_server_stop = 1;
}

static int create_listener(int port)
{
    int fd;
    int yes = 1;
    struct sockaddr_in addr;

    fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (fd == (int)mw_invalid_socket) {
        fprintf(stderr, "server: socket() failed: %s\n", strerror(errno));
        return -1;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
                   (const char *)&yes, sizeof(yes)) != 0) {
        fprintf(stderr, "server: setsockopt(SO_REUSEADDR) failed: %s\n", strerror(errno));
    }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "server: bind(:%d) failed: %s\n", port, strerror(errno));
        mw_close(fd);
        return -1;
    }
    if (listen(fd, 128) != 0) {
        fprintf(stderr, "server: listen() failed: %s\n", strerror(errno));
        mw_close(fd);
        return -1;
    }
    return fd;
}

int server_run(const Config *cfg)
{
    int listen_fd;
    Logger log;
    HandlerContext ctx;
    ThreadPool *pool;
    struct sockaddr_in peer;
    socklen_t peer_len;

    if (!cfg) return -1;

#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);   /* Windows has no SIGPIPE */
#endif
    signal(SIGINT, on_stop_signal);
    signal(SIGTERM, on_stop_signal);
    mw_net_init();

    listen_fd = create_listener(cfg->port);
    if (listen_fd < 0) {
        mw_net_cleanup();
        return -1;
    }

    logger_init(&log, cfg->log_path);
    ctx.config = (Config *)cfg;
    ctx.logger = &log;

    pool = threadpool_create(cfg->threads, cfg->queue_size, &ctx);
    if (!pool) {
        fprintf(stderr, "server: failed to create thread pool\n");
        mw_close(listen_fd);
        logger_close(&log);
        mw_net_cleanup();
        return -1;
    }

    logger_message(&log, "miniweb/1.0 starting: 0.0.0.0:%d, %d workers, webroot=%s",
                   cfg->port, cfg->threads, cfg->webroot);
    printf("Serving at http://localhost:%d/  (Ctrl+C to stop)\n", cfg->port);
    fflush(stdout);

    /* select() with a 1s timeout keeps the accept loop interruptible by the
     * signal flag without needing a self-pipe. */
    while (!g_server_stop) {
        fd_set readfds;
        struct timeval tv;
        int ready;
        int client_fd;
        char ip[INET_ADDRSTRLEN] = "-";

        FD_ZERO(&readfds);
        FD_SET(listen_fd, &readfds);
        tv.tv_sec = 1;
        tv.tv_usec = 0;

        ready = select(listen_fd + 1, &readfds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) continue;
            fprintf(stderr, "server: select() failed: %s\n", strerror(errno));
            break;
        }
        if (ready == 0 || !FD_ISSET(listen_fd, &readfds)) continue;

        peer_len = sizeof(peer);
        client_fd = (int)accept(listen_fd, (struct sockaddr *)&peer, &peer_len);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            if (!g_server_stop)
                fprintf(stderr, "server: accept() failed: %s\n", strerror(errno));
            continue;
        }
        {
            /* Winsock wants a DWORD here, POSIX wants struct timeval. */
#ifdef _WIN32
            DWORD recv_timeout = 15000;
#else
            struct timeval recv_timeout;
            recv_timeout.tv_sec = 15;
            recv_timeout.tv_usec = 0;
#endif
            (void)setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO,
                             (const char *)&recv_timeout, sizeof(recv_timeout));
        }
        (void)inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip));

        if (threadpool_submit(pool, client_fd, ip) != 0) {
            /* pool already closed the fd on shutdown */
        }
    }

    logger_message(&log, "shutdown signal received; closing listener and draining %s",
                   "queued requests");
    mw_close(listen_fd);
    threadpool_destroy(pool);       /* joins workers; they finish their tasks */
    logger_message(&log, "bye");
    logger_close(&log);
    mw_net_cleanup();
    return 0;
}
