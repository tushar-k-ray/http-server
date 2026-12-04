#include "thread_pool.h"
#include "logger.h"

#include <pthread.h>
#include <stdlib.h>

typedef struct {
    task_fn_t fn;
    void *arg;
} task_t;

struct thread_pool {
    pthread_t *threads;
    size_t num_threads;

    task_t *queue;
    size_t capacity;
    size_t head;
    size_t tail;
    size_t count;

    pthread_mutex_t mutex;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
    bool shutdown;
};

static void *worker_loop(void *arg) {
    thread_pool_t *pool = (thread_pool_t *)arg;

    for (;;) {
        pthread_mutex_lock(&pool->mutex);
        while (pool->count == 0 && !pool->shutdown) {
            pthread_cond_wait(&pool->not_empty, &pool->mutex);
        }

        if (pool->count == 0 && pool->shutdown) {
            pthread_mutex_unlock(&pool->mutex);
            break;
        }

        task_t task = pool->queue[pool->head];
        pool->head = (pool->head + 1) % pool->capacity;
        pool->count--;

        pthread_cond_signal(&pool->not_full);
        pthread_mutex_unlock(&pool->mutex);

        task.fn(task.arg);
    }
    return NULL;
}

thread_pool_t *thread_pool_create(size_t num_threads, size_t queue_cap) {
    if (num_threads == 0 || queue_cap == 0) {
        return NULL;
    }

    thread_pool_t *pool = calloc(1, sizeof(*pool));
    if (!pool) {
        return NULL;
    }

    pool->threads = calloc(num_threads, sizeof(pthread_t));
    pool->queue = calloc(queue_cap, sizeof(task_t));
    if (!pool->threads || !pool->queue) {
        free(pool->threads);
        free(pool->queue);
        free(pool);
        return NULL;
    }

    pool->num_threads = num_threads;
    pool->capacity = queue_cap;

    if (pthread_mutex_init(&pool->mutex, NULL) != 0 ||
        pthread_cond_init(&pool->not_empty, NULL) != 0 ||
        pthread_cond_init(&pool->not_full, NULL) != 0) {
        free(pool->threads);
        free(pool->queue);
        free(pool);
        return NULL;
    }

    for (size_t i = 0; i < num_threads; i++) {
        if (pthread_create(&pool->threads[i], NULL, worker_loop, pool) != 0) {
            LOG_ERROR("Failed to create worker thread %zu", i);
            pool->num_threads = i;
            thread_pool_destroy(pool);
            return NULL;
        }
    }

    return pool;
}

bool thread_pool_submit(thread_pool_t *pool, task_fn_t fn, void *arg) {
    if (!pool || !fn) {
        return false;
    }

    pthread_mutex_lock(&pool->mutex);
    while (pool->count == pool->capacity && !pool->shutdown) {
        pthread_cond_wait(&pool->not_full, &pool->mutex);
    }

    if (pool->shutdown) {
        pthread_mutex_unlock(&pool->mutex);
        return false;
    }

    pool->queue[pool->tail].fn = fn;
    pool->queue[pool->tail].arg = arg;
    pool->tail = (pool->tail + 1) % pool->capacity;
    pool->count++;

    pthread_cond_signal(&pool->not_empty);
    pthread_mutex_unlock(&pool->mutex);
    return true;
}

void thread_pool_destroy(thread_pool_t *pool) {
    if (!pool) {
        return;
    }

    pthread_mutex_lock(&pool->mutex);
    pool->shutdown = true;
    pthread_cond_broadcast(&pool->not_empty);
    pthread_cond_broadcast(&pool->not_full);
    pthread_mutex_unlock(&pool->mutex);

    for (size_t i = 0; i < pool->num_threads; i++) {
        pthread_join(pool->threads[i], NULL);
    }

    pthread_mutex_destroy(&pool->mutex);
    pthread_cond_destroy(&pool->not_empty);
    pthread_cond_destroy(&pool->not_full);
    free(pool->threads);
    free(pool->queue);
    free(pool);
}
