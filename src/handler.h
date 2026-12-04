#ifndef MINIWEB_HANDLER_H
#define MINIWEB_HANDLER_H

#include "config.h"
#include "logger.h"

typedef struct {
    int  fd;
    char ip[INET_ADDRSTRLEN];
} ClientTask;

typedef struct {
    Config *config;
    Logger *logger;
} HandlerContext;

/* Handles one accepted connection end-to-end and closes the fd. */
void handler_handle_client(ClientTask *task, HandlerContext *ctx);

#endif /* MINIWEB_HANDLER_H */
