#ifndef THREAD_POOL_H
#define THREAD_POOL_H

#include <stdbool.h>
#include <stddef.h>

typedef struct thread_pool thread_pool_t;
typedef void (*task_fn_t)(void *arg);

/**
 * Create a bounded thread pool with `num_threads` workers and `queue_cap` slots.
 * Returns NULL on invalid arguments or allocation/pthread failure.
 */
thread_pool_t *thread_pool_create(size_t num_threads, size_t queue_cap);

/**
 * Submit a task to the pool.
 * Blocks if the queue is full unless shutting down.
 * Returns false if pool is NULL or shutting down.
 */
bool thread_pool_submit(thread_pool_t *pool, task_fn_t fn, void *arg);

/**
 * Gracefully shut down the pool: wait for queued tasks to finish, join all workers,
 * and free all resources.
 */
void thread_pool_destroy(thread_pool_t *pool);

#endif /* THREAD_POOL_H */
