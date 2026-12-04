#ifndef MINIWEB_THREADPOOL_H
#define MINIWEB_THREADPOOL_H

#include "handler.h"

typedef struct ThreadPool ThreadPool;

/* Create `nthreads` workers. Returns NULL on allocation failure. */
ThreadPool *threadpool_create(int nthreads, int queue_size, HandlerContext *ctx);

/* Enqueue one accepted connection. Blocks while the queue is full.
 * Returns -1 (and closes fd) if the pool is shutting down. */
int threadpool_submit(ThreadPool *pool, int fd, const char *ip);

/* Signal shutdown, wake all workers, join them. Workers drain the queue
 * before exiting, so in-flight / queued requests are completed. */
void threadpool_destroy(ThreadPool *pool);

#endif /* MINIWEB_THREADPOOL_H */
