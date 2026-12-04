#ifndef MINIWEB_SERVER_H
#define MINIWEB_SERVER_H

#include "config.h"

/* Set by SIGINT / SIGTERM. */
extern volatile sig_atomic_t g_server_stop;

int server_run(const Config *cfg);

#endif /* MINIWEB_SERVER_H */
