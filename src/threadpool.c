#include "threadpool.h"

struct ThreadPool {
    pthread_mutex_t lock;
    pthread_cond_t  not_empty;
    pthread_cond_t  not_full;

    ClientTask *queue;
    int         capacity;
    int         front;
    int         rear;
    int         count;

    pthread_t  *threads;
    int         nthreads;
    int         shutdown;

    HandlerContext *ctx;
};

static void *worker(void *arg)
{
    ThreadPool *pool = (ThreadPool *)arg;

    for (;;) {
        ClientTask task;

        pthread_mutex_lock(&pool->lock);
        while (pool->count == 0 && !pool->shutdown)
            pthread_cond_wait(&pool->not_empty, &pool->lock);

        /* No more work and shutdown requested: drain complete, leave. */
        if (pool->count == 0 && pool->shutdown) {
            pthread_mutex_unlock(&pool->lock);
            break;
        }

        task = pool->queue[pool->front];
        pool->front = (pool->front + 1) % pool->capacity;
        --pool->count;
        pthread_cond_signal(&pool->not_full);
        pthread_mutex_unlock(&pool->lock);

        handler_handle_client(&task, pool->ctx);
    }
    return NULL;
}

ThreadPool *threadpool_create(int nthreads, int queue_size, HandlerContext *ctx)
{
    ThreadPool *pool;
    int i;

    if (nthreads < 1 || queue_size < 1 || !ctx) return NULL;

    pool = (ThreadPool *)calloc(1, sizeof(*pool));
    if (!pool) return NULL;
    pool->queue = (ClientTask *)calloc((size_t)queue_size, sizeof(ClientTask));
    pool->threads = (pthread_t *)calloc((size_t)nthreads, sizeof(pthread_t));
    if (!pool->queue || !pool->threads) {
        free(pool->queue);
        free(pool->threads);
        free(pool);
        return NULL;
    }

    pool->capacity = queue_size;
    pool->nthreads = nthreads;
    pool->ctx = ctx;
    pthread_mutex_init(&pool->lock, NULL);
    pthread_cond_init(&pool->not_empty, NULL);
    pthread_cond_init(&pool->not_full, NULL);

    for (i = 0; i < nthreads; ++i) {
        if (pthread_create(&pool->threads[i], NULL, worker, pool) != 0) {
            /* Roll back the threads that were started. */
            int started = i;
            pthread_mutex_lock(&pool->lock);
            pool->shutdown = 1;
            pthread_cond_broadcast(&pool->not_empty);
            pthread_mutex_unlock(&pool->lock);
            for (i = 0; i < started; ++i)
                pthread_join(pool->threads[i], NULL);
            pthread_cond_destroy(&pool->not_full);
            pthread_cond_destroy(&pool->not_empty);
            pthread_mutex_destroy(&pool->lock);
            free(pool->queue);
            free(pool->threads);
            free(pool);
            return NULL;
        }
    }
    return pool;
}

int threadpool_submit(ThreadPool *pool, int fd, const char *ip)
{
    if (!pool) { mw_close(fd); return -1; }

    pthread_mutex_lock(&pool->lock);
    while (pool->count == pool->capacity && !pool->shutdown)
        pthread_cond_wait(&pool->not_full, &pool->lock);

    if (pool->shutdown) {
        pthread_mutex_unlock(&pool->lock);
        mw_close(fd);
        return -1;
    }

    pool->queue[pool->rear].fd = fd;
    snprintf(pool->queue[pool->rear].ip, sizeof(pool->queue[pool->rear].ip),
             "%s", ip ? ip : "-");
    pool->rear = (pool->rear + 1) % pool->capacity;
    ++pool->count;
    pthread_cond_signal(&pool->not_empty);
    pthread_mutex_unlock(&pool->lock);
    return 0;
}

void threadpool_destroy(ThreadPool *pool)
{
    int i;
    if (!pool) return;

    pthread_mutex_lock(&pool->lock);
    pool->shutdown = 1;
    pthread_cond_broadcast(&pool->not_empty);
    pthread_cond_broadcast(&pool->not_full);
    pthread_mutex_unlock(&pool->lock);

    for (i = 0; i < pool->nthreads; ++i)
        pthread_join(pool->threads[i], NULL);

    pthread_cond_destroy(&pool->not_full);
    pthread_cond_destroy(&pool->not_empty);
    pthread_mutex_destroy(&pool->lock);
    free(pool->queue);
    free(pool->threads);
    free(pool);
}
